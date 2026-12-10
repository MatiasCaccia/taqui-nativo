// El motor que pasó la prueba E3: miniaudio sobre PulseAudio (en Windows, WASAPI, con el sonido del sistema por
// «loopback»), 48 kHz por fuente, remuestreado a 16 kHz y mezclado.
#include "audio/captura.h"

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#include "audio/archivos.h"
#include "audio/huella.h"
#include "audio/medicion.h"
#include "audio/mezcla.h"
#include "audio/remuestreo.h"
#include "audio/rutas.h"
#include "audio/wav.h"

namespace taqui::audio {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr std::uint32_t hz_entrada = 48000;
constexpr double calentamiento_s = 0.5;    // se descarta mientras se acomodan las conexiones
constexpr double sin_audio_s = 3.0;        // si una fuente no entrega nada en este tiempo, no se graba
constexpr double asentar_cada_s = 5.0;
constexpr double vigilar_cada_s = 0.25;
constexpr double dejo_de_llegar_s = 1.0;   // sin audio durante este tiempo, la fuente se reabre
constexpr double margen_del_relleno_s = 0.4;  // el silencio se pone un poco por detrás del reloj
constexpr double espera_del_cierre_s = 3.0;   // lo que se espera a que se cierren los dispositivos
constexpr std::size_t cola_maxima = 5 * hz_entrada, para_la_continuidad = 10 * hz_entrada;
constexpr const char* grabando = "grabando (si queda así, la grabación se interrumpió)";

double reloj() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

double milesimas(double segundos) { return std::round(segundos * 1000) / 1000; }

constexpr const char* sufijo_monitor = ".monitor";

/// El id de un dispositivo como texto UTF-8.
std::string texto_de(const ma_device_id& id) {
#ifdef _WIN32
    return en_utf8(fs::path(std::wstring(id.wasapi)));
#else
    return id.pulse;
#endif
}

struct Contexto {
    ma_context ma{};
    Contexto() {
#ifdef _WIN32
        const ma_backend solo[] = {ma_backend_wasapi};  // el sonido del sistema es el «loopback» de una salida
        ma_context_config pedido = ma_context_config_init();
        if (ma_context_init(solo, 1, &pedido, &ma) != MA_SUCCESS)
            throw ErrorAudio("No se pudo iniciar el audio de Windows (WASAPI).");
#else
        const ma_backend solo[] = {ma_backend_pulseaudio};  // sin él no hay monitor de la salida
        ma_context_config pedido = ma_context_config_init();
        pedido.pulse.pApplicationName = "Taquí";
        pedido.pulse.tryAutoSpawn = MA_FALSE;
        if (ma_context_init(solo, 1, &pedido, &ma) != MA_SUCCESS)
            throw ErrorAudio("No hay un servidor de sonido PulseAudio o PipeWire. Grabar funciona solo en Linux y Windows.");
#endif
    }
    ~Contexto() { ma_context_uninit(&ma); }
    Contexto(const Contexto&) = delete;
    Contexto& operator=(const Contexto&) = delete;

    std::vector<Dispositivo> dispositivos() {
        ma_device_info *salidas = nullptr, *entradas = nullptr;
        ma_uint32 cuantas_salidas = 0, cuantas_entradas = 0;
        if (ma_context_get_devices(&ma, &salidas, &cuantas_salidas, &entradas, &cuantas_entradas) != MA_SUCCESS)
            throw ErrorAudio("No se pudieron listar los dispositivos de audio.");
        std::vector<Dispositivo> lista;
        for (ma_uint32 i = 0; i < cuantas_salidas; ++i) {
            lista.push_back({texto_de(salidas[i].id), salidas[i].name, false, salidas[i].isDefault != 0});
#ifdef _WIN32
            // Como en PulseAudio, lo que suena por cada salida figura entre las entradas con el sufijo «.monitor».
            lista.push_back({texto_de(salidas[i].id) + sufijo_monitor, std::string("Monitor de ") + salidas[i].name, true, false});
#endif
        }
        for (ma_uint32 i = 0; i < cuantas_entradas; ++i)
            lista.push_back({texto_de(entradas[i].id), entradas[i].name, true, entradas[i].isDefault != 0});
        return lista;
    }
};

ma_device_id id_de(const std::string& id) {
    ma_device_id salida;
    std::memset(&salida, 0, sizeof salida);
#ifdef _WIN32
    const std::wstring ancho = desde_utf8(id).wstring();
    std::memcpy(salida.wasapi, ancho.data(), std::min(ancho.size(), std::size(salida.wasapi) - 1) * sizeof(wchar_t));
#else
    std::memcpy(salida.pulse, id.data(), std::min(id.size(), sizeof salida.pulse - 1));
#endif
    return salida;
}

/// Una fuente abierta. El audio lo entrega un hilo de miniaudio.
struct Fuente {
    std::string nombre, id, dispositivo;  ///< `id` y `dispositivo`: lo que tiene abierto
    ma_device aparato{};
    Remuestreo remuestreo{hz_entrada};
    bool con_aparato = false;
    double abierta_en = 0;

    std::mutex candado;  // para lo que sigue, que se llena desde el otro hilo
    std::vector<float> cola;
    double desde = std::numeric_limits<double>::infinity(), primera = 0, ultima = 0;
    double hasta = std::numeric_limits<double>::infinity();  ///< lo que empiece después ya no cuenta
    double real = 0, volvio = 0;  ///< cuándo llegó audio por última vez y desde cuándo volvió tras un corte
    bool esperando = false;       ///< hubo un corte y todavía no volvió a llegar audio
    std::uint64_t cuadros = 0, rellenos = 0, desbordes = 0;

    std::vector<float> original;  ///< los primeros 10 s sin remuestrear

    Fuente() = default;
    Fuente(const Fuente&) = delete;
    Fuente& operator=(const Fuente&) = delete;
    ~Fuente() { cerrar(); }

    void cerrar() {
        // El `stop` antes del `uninit` no es de adorno: sin él, cerrar un dispositivo que desapareció cuelga (E3).
        if (!con_aparato) return;
        ma_device_stop(&aparato);
        ma_device_uninit(&aparato);
        con_aparato = false;
    }

    /// Pone silencio hasta `t`, para que la fuente no se atrase respecto del reloj. Con el candado tomado.
    void rellenar_hasta(double t) {
        const double deberia = (t - primera) * hz_entrada, hay = static_cast<double>(cuadros + rellenos);
        if (cuadros == 0 || deberia <= hay) return;
        const auto faltan = static_cast<std::uint64_t>(deberia - hay);
        cola.insert(cola.end(), static_cast<std::size_t>(faltan), 0.0F);
        rellenos += faltan;
        ultima = t;
    }

    static void recibir(ma_device* aparato, void*, const void* entrada, ma_uint32 cuantos) {
        auto& f = *static_cast<Fuente*>(aparato->pUserData);
        const double ahora = reloj(), empezo = ahora - static_cast<double>(cuantos) / hz_entrada;
        const std::lock_guard<std::mutex> guardia(f.candado);
        if (ahora < f.desde || empezo >= f.hasta) return;
        if (f.cuadros == 0) f.primera = empezo;
        if (f.esperando) {
            f.rellenar_hasta(empezo);
            f.esperando = false;
            f.volvio = empezo;
        }
        f.ultima = f.real = ahora;
        f.cuadros += cuantos;
        if (f.cola.size() + cuantos > cola_maxima) {
            f.desbordes += cuantos;
            return;
        }
        const auto* x = static_cast<const float*>(entrada);
        for (ma_uint32 i = 0; i < cuantos; ++i) f.cola.push_back(0.5F * (x[2 * i] + x[2 * i + 1]));
    }

    void abrir(Contexto& contexto, const char* cual, const std::string& pedido_de, const std::string& como_se_llama) {
        {
            const std::lock_guard<std::mutex> guardia(candado);
            nombre = cual;
            id = pedido_de;
            dispositivo = como_se_llama;
            cola.reserve(cola_maxima);
        }
        // En Windows lo que suena por una salida se captura abriéndola como «loopback»: el id es el de la salida.
        const std::string sufijo = sufijo_monitor;
        const bool es_monitor = id.size() > sufijo.size() && id.ends_with(sufijo);
#ifdef _WIN32
        ma_device_id pedido_id = id_de(es_monitor ? id.substr(0, id.size() - sufijo.size()) : id);
        ma_device_config pedido = ma_device_config_init(es_monitor ? ma_device_type_loopback : ma_device_type_capture);
#else
        ma_device_id pedido_id = id_de(id);
        ma_device_config pedido = ma_device_config_init(ma_device_type_capture);
#endif
        pedido.capture.pDeviceID = &pedido_id;  // con id, PipeWire no la mueve sola: de eso se encarga el vigía
        pedido.capture.format = ma_format_f32;
        pedido.capture.channels = 2;
        pedido.sampleRate = hz_entrada;
        pedido.periodSizeInMilliseconds = 20;
        pedido.dataCallback = &Fuente::recibir;
        pedido.pUserData = this;
#ifndef _WIN32
        pedido.pulse.pStreamNameCapture = cual;
#endif
        static_cast<void>(es_monitor);
        if (ma_device_init(&contexto.ma, &pedido, &aparato) != MA_SUCCESS)
            throw ErrorAudio("No se pudo abrir " + como_se_llama + " (" + cual + ").");
        con_aparato = true;
        abierta_en = reloj();
    }

    void arrancar() {
        if (ma_device_start(&aparato) != MA_SUCCESS) throw ErrorAudio("No arrancó la captura de " + dispositivo + ".");
    }

    /// Lo que llegó desde la última vez, ya a 16 kHz.
    std::vector<float> vaciar() {
        std::vector<float> llegado;
        llegado.reserve(cola_maxima);
        {
            const std::lock_guard<std::mutex> guardia(candado);
            llegado.swap(cola);
        }
        if (original.size() < para_la_continuidad)
            original.insert(original.end(), llegado.begin(), llegado.end());
        return remuestreo.pasar(llegado);
    }
};

/// Lo que tiene que abrir una fuente.
struct Destino {
    std::string id, nombre;
};

/// Cómo se elige el dispositivo de cada fuente: siguiendo al predeterminado o con los que se pidieron.
struct Eleccion {
    bool automatica = true;
    std::string pedidos[2];       ///< los ids, si no es automática
    bool vale_un_monitor = false;  ///< la entrada predeterminada ya era un monitor al empezar

    std::optional<Destino> operator()(const std::vector<Dispositivo>& lista, std::size_t fuente) const {
        for (const auto& d : lista) {
            if (!automatica) {
                if (d.entrada && d.id == pedidos[fuente]) return Destino{d.id, d.nombre};
            } else if (d.predeterminado && fuente == 1 && !d.entrada) {
                if (d.id != "auto_null") return Destino{d.id + ".monitor", "Monitor de " + d.nombre};  // la de relleno
            } else if (d.predeterminado && fuente == 0 && d.entrada) {
                // Sin micrófono, el servidor ofrece como entrada lo que suena: grabarlo sería duplicar el sistema.
                if (vale_un_monitor || !d.id.ends_with(".monitor")) return Destino{d.id, d.nombre};
            }
        }
        return std::nullopt;
    }
};

/// Los dispositivos de una grabación. Los comparten quien escribe el audio y el hilo que los vigila: si una llamada al
/// servidor de sonido no vuelve, ese hilo se abandona con ellos y la grabación se termina igual.
struct Aparatos {
    Contexto contexto;
    Fuente fuentes[2];
};

/// Mira desde su propio hilo que cada fuente tenga abierto lo que le toca y que siga llegando audio; si no, la reabre.
/// Desde que arranca, solo ese hilo toca los dispositivos. Quien escribe el audio pone el silencio y se lleva las
/// novedades y los cortes sin esperarlo nunca.
class Vigia {
public:
    Vigia(std::shared_ptr<Aparatos> aparatos, Eleccion eleccion, double primera, std::function<void()> al_vigilar)
        : aparatos_(std::move(aparatos)), eleccion_(std::move(eleccion)), primera_(primera), al_vigilar_(std::move(al_vigilar)) {}

    /// El hilo: vigila hasta que le pidan cerrar y entonces cierra los dispositivos.
    void correr() {
        while (!hay_que_cerrar()) {
            if (al_vigilar_) al_vigilar_();
            revisar();
        }
        for (auto& f : aparatos_->fuentes) f.cerrar();
        {
            const std::lock_guard<std::mutex> guardia(candado_);
            cerrado_ = true;
        }
        aviso_.notify_all();
    }

    /// Pide cerrar y espera hasta `segundos`. Falso si el hilo no contestó.
    bool cerrar(double segundos) {
        std::unique_lock<std::mutex> guardia(candado_);
        cerrar_ = true;
        aviso_.notify_all();
        return aviso_.wait_for(guardia, std::chrono::duration<double>(segundos), [&] { return cerrado_; });
    }

    /// Cambia lo que se pide para cada fuente; en la próxima vuelta el vigía reabre la que no coincida.
    void elegir(const std::string& mic, const std::string& sistema) {
        const std::lock_guard<std::mutex> guardia(candado_);
        eleccion_.automatica = mic.empty() && sistema.empty();
        eleccion_.pedidos[0] = mic;
        eleccion_.pedidos[1] = sistema;
    }

    /// Pone silencio, hasta un poco antes de `ahora`, donde falta audio.
    void rellenar(double ahora) {
        const std::lock_guard<std::mutex> guardia(candado_);
        for (std::size_t i = 0; i < 2; ++i) {
            Fuente& f = aparatos_->fuentes[i];
            const std::lock_guard<std::mutex> de_la_fuente(f.candado);
            if (!f.esperando && ahora - f.real > dejo_de_llegar_s) {
                f.esperando = true;
                anotar_corte(i, "sin_audio", f.real);
            }
            if (f.esperando) f.rellenar_hasta(ahora - margen_del_relleno_s);
        }
    }

    /// Con qué quedó cada fuente que cambió desde la vez anterior.
    std::vector<std::pair<std::size_t, std::string>> novedades() {
        const std::lock_guard<std::mutex> guardia(candado_);
        return std::exchange(novedades_, {});
    }

    /// Al terminar: completa las fuentes que seguían sin audio y devuelve los cortes, ya cerrados.
    json terminar(double termina) {
        const std::lock_guard<std::mutex> guardia(candado_);
        for (std::size_t i = 0; i < 2; ++i) {
            Fuente& f = aparatos_->fuentes[i];
            const std::lock_guard<std::mutex> de_la_fuente(f.candado);
            if (f.esperando) f.rellenar_hasta(termina);
            if (corte_[i])
                cerrar_corte(i, f.esperando ? termina : f.volvio, f.esperando ? json() : json(f.dispositivo));
        }
        return cortes_;
    }

private:
    bool hay_que_cerrar() {
        std::unique_lock<std::mutex> guardia(candado_);
        return aviso_.wait_for(guardia, std::chrono::duration<double>(vigilar_cada_s), [&] { return cerrar_; });
    }

    void revisar() {
        std::vector<Dispositivo> lista;
        try {
            lista = aparatos_->contexto.dispositivos();
        } catch (const ErrorAudio&) {
            return;  // sin lista no se decide nada; se vuelve a mirar enseguida
        }
        Eleccion eleccion;
        {
            const std::lock_guard<std::mutex> guardia(candado_);
            eleccion = eleccion_;
        }
        for (std::size_t i = 0; i < 2; ++i) revisar(aparatos_->fuentes[i], i, eleccion(lista, i));
    }

    void revisar(Fuente& f, std::size_t i, const std::optional<Destino>& toca) {
        double real = 0;
        {
            const std::lock_guard<std::mutex> guardia(candado_);
            const std::lock_guard<std::mutex> de_la_fuente(f.candado);
            real = f.real;
            if (corte_[i] && !f.esperando) {
                cerrar_corte(i, f.volvio, f.dispositivo);
                sin_[i] = false;
                novedades_.emplace_back(i, f.dispositivo);
            }
        }
        if (!toca) {
            if (sin_[i] && !f.con_aparato) return;
            cortar(f, i, "sin_dispositivo");
            const std::lock_guard<std::mutex> guardia(candado_);
            if (corte_[i]) (*corte_[i])["motivo"] = "sin_dispositivo";
            if (!sin_[i]) novedades_.emplace_back(i, "");
            sin_[i] = true;
            return;
        }
        const bool otro = !f.con_aparato || toca->id != f.id;
        if (!otro && reloj() - std::max(real, f.abierta_en) <= dejo_de_llegar_s) return;
        cortar(f, i, otro ? "cambio" : "sin_audio");
        try {
            f.abrir(aparatos_->contexto, i == 0 ? "mic" : "sistema", toca->id, toca->nombre);
            f.arrancar();
        } catch (const ErrorAudio&) {
            f.cerrar();  // se reintenta en la próxima vuelta
        }
    }

    /// Cierra lo que hubiera abierto y deja la fuente esperando audio.
    void cortar(Fuente& f, std::size_t i, const char* motivo) {
        f.cerrar();  // antes de mirar cuándo llegó lo último: al cerrar puede entregar una tanda más
        const std::lock_guard<std::mutex> guardia(candado_);
        const std::lock_guard<std::mutex> de_la_fuente(f.candado);
        f.esperando = true;
        anotar_corte(i, motivo, f.real);
    }

    /// Si no había ya uno abierto en esa fuente. Con los candados tomados.
    void anotar_corte(std::size_t i, const char* motivo, double desde) {
        if (!corte_[i])
            corte_[i] = json{{"fuente", i == 0 ? "mic" : "sistema"}, {"a_los_s", milesimas(desde - primera_)}, {"motivo", motivo}};
    }

    void cerrar_corte(std::size_t i, double hasta, const json& dispositivo) {
        (*corte_[i])["hasta_s"] = milesimas(hasta - primera_);
        (*corte_[i])["dispositivo"] = dispositivo;
        cortes_.push_back(*corte_[i]);
        corte_[i].reset();
    }

    const std::shared_ptr<Aparatos> aparatos_;
    Eleccion eleccion_;  // con `candado_`
    const double primera_;
    const std::function<void()> al_vigilar_;

    std::mutex candado_;  // para lo que sigue; se toma antes que el de una fuente y nunca durante una llamada al audio
    std::condition_variable aviso_;
    bool cerrar_ = false, cerrado_ = false;
    std::optional<json> corte_[2];
    bool sin_[2] = {false, false};  ///< ya se avisó que no hay con qué grabarla (solo lo usa el hilo)
    std::vector<std::pair<std::size_t, std::string>> novedades_;
    json cortes_ = json::array();
};

/// El vigía y su hilo. Al terminar se le piden los dispositivos cerrados; si no contesta, se lo abandona.
class Vigilancia {
public:
    Vigilancia() = default;
    Vigilancia(const Vigilancia&) = delete;
    Vigilancia& operator=(const Vigilancia&) = delete;
    ~Vigilancia() { cerrar(); }

    void empezar(std::shared_ptr<Vigia> vigia) {
        vigia_ = std::move(vigia);
        hilo_ = std::thread([v = vigia_] { v->correr(); });
    }
    Vigia* operator->() const { return vigia_.get(); }
    explicit operator bool() const { return vigia_ != nullptr; }

    void cerrar() {
        if (!hilo_.joinable()) return;
        if (vigia_->cerrar(espera_del_cierre_s)) hilo_.join();
        else hilo_.detach();
    }

private:
    std::shared_ptr<Vigia> vigia_;
    std::thread hilo_;
};

/// El tono de prueba por la salida predeterminada. Se abre antes de grabar, en silencio, para no tocar las conexiones
/// en medio de la captura.
struct Tono {
    ma_device aparato{};
    bool con_aparato = false;
    std::atomic<bool> disparado{false};
    std::atomic<double> salio{0.0};
    std::size_t van = 0;

    static void entregar(ma_device* aparato, void* salida, const void*, ma_uint32 pedidas) {
        auto& t = *static_cast<Tono*>(aparato->pUserData);
        if (!t.disparado.load()) return;
        auto* y = static_cast<float*>(salida);
        const auto largo = static_cast<std::size_t>(tono_s * hz_entrada);
        if (t.van == 0) t.salio.store(reloj());
        // Corrido media muestra: así ninguna cae justo en cero y la prueba de continuidad no ve huecos donde no hay.
        for (ma_uint32 i = 0; i < pedidas && t.van < largo; ++i, ++t.van)
            y[i] = static_cast<float>(
                0.3 * std::sin(6.283185307179586 * tono_hz * (static_cast<double>(t.van) + 0.5) / hz_entrada));
    }

    void abrir(Contexto& contexto) {
        ma_device_config pedido = ma_device_config_init(ma_device_type_playback);
        pedido.playback.format = ma_format_f32;
        pedido.playback.channels = 1;
        pedido.sampleRate = hz_entrada;
        pedido.periodSizeInMilliseconds = 20;
        pedido.dataCallback = &Tono::entregar;
        pedido.pUserData = this;
        if (ma_device_init(&contexto.ma, &pedido, &aparato) != MA_SUCCESS)
            throw ErrorAudio("No se pudo abrir la salida para el tono de prueba.");
        con_aparato = true;
        if (ma_device_start(&aparato) != MA_SUCCESS) throw ErrorAudio("No arrancó la salida del tono de prueba.");
    }

    ~Tono() {
        if (con_aparato) {
            ma_device_stop(&aparato);
            ma_device_uninit(&aparato);
        }
    }
};

/// El mezclador de una grabación: aplica lo que se pide y anota cada cambio con su momento. Los que se hacen seguidos
/// en una misma fuente (arrastrar el control) quedan como uno.
class Mezclador {
public:
    void aplicar(const std::vector<Orden>& ordenes, double a_los_s, Mezcla& mezcla) {
        for (const Orden& o : ordenes) {
            if (o.fuente > 1 || o.control == actual_[o.fuente]) continue;
            const bool silencio_distinto = o.control.silencio != actual_[o.fuente].silencio;
            actual_[o.fuente] = o.control;
            mezcla.ajustar(o.fuente, ganancia_de(o.control));
            const char* fuente = o.fuente == 0 ? "mic" : "sistema";
            const bool seguido = !silencio_distinto && !cambios_.empty() && cambios_.back().at("fuente") == fuente &&
                                 a_los_s - cambios_.back().at("a_los_s").get<double>() < 0.5;
            if (!seguido) cambios_.push_back({{"a_los_s", milesimas(a_los_s)}, {"fuente", fuente}});
            cambios_.back()["volumen_db"] = o.control.volumen_db;
            cambios_.back()["silencio"] = o.control.silencio;
        }
    }
    const json& cambios() const { return cambios_; }

private:
    Control actual_[2];
    json cambios_ = json::array();
};

/// Reemplaza el reporte de una vez: nunca queda a medio escribir.
void anotar(const fs::path& ruta, const json& datos) {
    fs::path temporal = ruta.parent_path() / ("." + en_utf8(ruta.filename()) + ".tmp");
    std::error_code error;
    if (escribir_asentado(temporal, datos.dump(2) + "\n")) fs::rename(temporal, ruta, error);
    else error = std::make_error_code(std::errc::io_error);
    if (!error) return;
    fs::remove(temporal, error);
    throw ErrorAudio("No se pudo escribir " + en_utf8(ruta) + ".");
}

fs::path nombre_libre(const fs::path& carpeta, const std::string& base) {
    fs::path wav = carpeta / (base + ".wav");
    for (int n = 2; fs::exists(wav) || fs::exists(fs::path(wav).replace_extension(".json")); ++n)
        wav = carpeta / (base + "_" + std::to_string(n) + ".wav");
    return wav;
}

}  // namespace

std::vector<Dispositivo> dispositivos_de_audio() { return Contexto().dispositivos(); }

namespace {

/// Qué se abre para cada fuente: lo pedido, o el micrófono y la salida predeterminados si no se pidió nada.
struct Elegidos {
    bool automatico = true;
    Eleccion eleccion;
    Destino destinos[2];
};

Elegidos elegir(const std::vector<Dispositivo>& lista, const std::string& mic, const std::string& sistema) {
    const auto buscar = [&](bool entrada, const std::string& id) -> const Dispositivo* {
        for (const auto& d : lista)
            if (d.entrada == entrada && (id.empty() ? d.predeterminado : d.id == id)) return &d;
        return nullptr;
    };
    Elegidos e;
    e.automatico = mic.empty() && sistema.empty();
    e.eleccion = Eleccion{e.automatico, {mic, sistema}, false};
    if (e.automatico) {
        const Dispositivo* micro = buscar(true, "");
        const Dispositivo* salida = buscar(false, "");
        if (!micro || !salida) throw ErrorAudio("No hay un micrófono y una salida de audio predeterminados.");
        e.eleccion.vale_un_monitor = micro->id.ends_with(".monitor");
        e.destinos[0] = {micro->id, micro->nombre};
        e.destinos[1] = {salida->id + ".monitor", "Monitor de " + salida->nombre};
    } else {
        for (std::size_t i = 0; i < 2; ++i) {
            const Dispositivo* d = buscar(true, e.eleccion.pedidos[i]);
            if (!d) throw ErrorAudio("No existe la entrada de audio «" + e.eleccion.pedidos[i] + "».");
            e.destinos[i] = {d->id, d->nombre};
        }
    }
    return e;
}

}  // namespace

Capturado capturar(const PedidoDeCaptura& pedido) {
    const auto aparatos = std::make_shared<Aparatos>();
    Contexto& contexto = aparatos->contexto;
    const Elegidos elegidos = elegir(contexto.dispositivos(), pedido.mic, pedido.sistema);
    const bool automatico = elegidos.automatico;
    Eleccion eleccion = elegidos.eleccion;  // cambia si piden otros equipos antes de que empiece a vigilar
    const Destino(&destinos)[2] = elegidos.destinos;

    Fuente(&fuentes)[2] = aparatos->fuentes;
    fuentes[0].abrir(contexto, "mic", destinos[0].id, destinos[0].nombre);
    fuentes[1].abrir(contexto, "sistema", destinos[1].id, destinos[1].nombre);
    std::unique_ptr<Tono> tono;
#ifdef _WIN32
    // El «loopback» de WASAPI no entrega nada mientras la salida está en silencio, y sin audio la fuente se daría por
    // cortada. Una salida abierta que reproduce silencio mantiene el flujo.
    constexpr bool mantener_la_salida = true;
#else
    constexpr bool mantener_la_salida = false;
#endif
    if (pedido.tono || mantener_la_salida) {
        tono = std::make_unique<Tono>();
        tono->abrir(contexto);
    }
    for (auto& f : fuentes) f.arrancar();
    const double empieza = reloj() + calentamiento_s;
    for (auto& f : fuentes) {
        const std::lock_guard<std::mutex> guardia(f.candado);
        f.desde = empieza;
    }
    const auto dormir = [] { std::this_thread::sleep_for(std::chrono::milliseconds(50)); };
    while (reloj() < empieza) dormir();
    constexpr const char* sin_nada = "La grabación se cortó antes de recibir audio; no se guardó nada.";
    if (pedido.cortar()) throw ErrorAudio(sin_nada);

    fs::create_directories(pedido.carpeta);
    const std::string inicio = pedido.hora("%Y-%m-%dT%H:%M:%S");
    Capturado hecho;
    hecho.wav = nombre_libre(pedido.carpeta, pedido.hora("%Y_%m_%d_%H_%M_%S"));
    hecho.informe_en = fs::path(hecho.wav).replace_extension(".json");
    const std::string modo = automatico ? "automático (PulseAudio)" : "manual";
    json en_curso = {{"archivo", en_utf8(hecho.wav.filename())},
                     {"inicio", inicio},
                     {"estado", grabando},
                     {"modo", modo},
                     {"dispositivos", {destinos[0].nombre, destinos[1].nombre}},
                     {"consentimiento", pedido.consentimiento}};

    EscritorWav wav(hecho.wav);
    Mezcla mezcla(2);
    Mezclador mezclador;
    const auto contar = [&](std::size_t i, const std::string& dispositivo) {
        if (pedido.cambio_de_dispositivo) pedido.cambio_de_dispositivo(i, dispositivo);
    };
    Vigilancia vigilancia;
    json interrupciones = json::array();
    double desfase[2] = {0, 0}, primera = 0, termina = 0;
    bool alineada = false;
    try {
        anotar(hecho.informe_en, en_curso);
        pedido.avisar("Grabando en " + en_utf8(hecho.wav) + ".");
        double contado = reloj();
        const auto pasar = [&] {
            for (std::size_t i = 0; i < 2; ++i) {
                mezcla.agregar(i, fuentes[i].vaciar());
            }
        };
        double asentado = reloj();
        for (bool seguir = true; seguir;) {
            dormir();
            const double ahora = reloj();
            seguir = !pedido.cortar() && !(pedido.duracion_s && ahora - empieza >= *pedido.duracion_s);
            if (!seguir) {
                termina = ahora;
                for (auto& f : fuentes) {
                    const std::lock_guard<std::mutex> guardia(f.candado);
                    f.hasta = termina;
                }
                if (vigilancia) {
                    vigilancia.cerrar();
                    interrupciones = vigilancia->terminar(termina);
                } else {
                    for (auto& f : fuentes) f.cerrar();
                }
            } else if (vigilancia) {
                vigilancia->rellenar(ahora);
                for (const auto& [fuente, dispositivo] : vigilancia->novedades()) contar(fuente, dispositivo);
            }
            pasar();
            if (!alineada) {
                double cuando[2];
                bool todas = true;
                for (std::size_t i = 0; i < 2; ++i) {
                    const std::lock_guard<std::mutex> guardia(fuentes[i].candado);
                    todas = todas && fuentes[i].cuadros > 0;
                    cuando[i] = fuentes[i].primera;
                }
                if (todas) {
                    primera = std::min(cuando[0], cuando[1]);
                    std::vector<std::size_t> silencio;
                    for (std::size_t i = 0; i < 2; ++i) {
                        desfase[i] = cuando[i] - primera;
                        silencio.push_back(static_cast<std::size_t>(std::llround(desfase[i] * frecuencia_hz)));
                    }
                    mezcla.alinear(silencio);
                    alineada = true;
                    en_curso["reloj_inicio_s"] = primera;
                    anotar(hecho.informe_en, en_curso);
                    for (std::size_t i = 0; i < 2; ++i) contar(i, destinos[i].nombre);
                    vigilancia.empezar(std::make_shared<Vigia>(aparatos, eleccion, primera, pedido.al_vigilar));
                } else if (ahora - empieza > sin_audio_s) {
                    for (auto& f : fuentes) {
                        const std::lock_guard<std::mutex> guardia(f.candado);
                        if (f.cuadros == 0) throw ErrorAudio("No llega audio de " + f.dispositivo + " (" + f.nombre + ").");
                    }
                }
            }
            if (tono && pedido.tono && !tono->disparado.load() && ahora - empieza >= tono_a_los_s) tono->disparado.store(true);
            if (pedido.ordenes)
                mezclador.aplicar(pedido.ordenes(), static_cast<double>(wav.muestras()) / frecuencia_hz, mezcla);
            if (pedido.equipos)
                if (const auto equipos = pedido.equipos()) {
                    eleccion.automatica = (*equipos)[0].empty() && (*equipos)[1].empty();
                    eleccion.pedidos[0] = (*equipos)[0];
                    eleccion.pedidos[1] = (*equipos)[1];
                    if (vigilancia) vigilancia->elegir((*equipos)[0], (*equipos)[1]);
                }
            wav.escribir(mezcla.sacar(!seguir));
            if (pedido.medir && reloj() - contado >= 0.1) {
                contado = reloj();
                pedido.medir(mezcla.tramo());
            }
            if (!seguir || reloj() - asentado >= asentar_cada_s) {
                wav.asegurar();
                asentado = reloj();
            }
        }
        if (wav.muestras() == 0) throw ErrorAudio(sin_nada);
    } catch (const std::exception& error) {
        if (wav.muestras() == 0) {
            std::error_code ignorado;
            fs::remove(hecho.informe_en, ignorado);
            fs::remove(hecho.wav, ignorado);
            throw;
        }
        throw ErrorAudio(std::string(error.what()) + " El audio hasta ese momento quedó en " + en_utf8(hecho.wav) + ".");
    }

    std::vector<FuenteMedida> medidas;
    for (std::size_t i = 0; i < 2; ++i) {
        const std::lock_guard<std::mutex> guardia(fuentes[i].candado);
        const Fuente& f = fuentes[i];
        FuenteMedida m;
        m.nombre = f.nombre;
        m.dispositivo = destinos[i].nombre;
        m.hz = hz_entrada;
        m.cuadros = f.cuadros;
        m.rellenos = f.rellenos;
        m.desbordes = f.desbordes;
        m.reloj_s = f.ultima - f.primera;
        m.desfase_s = desfase[i];
        m.rms = mezcla.rms(i);
        m.pico = mezcla.pico(i);
        medidas.push_back(m);
    }
    std::optional<TonoMedido> medido;
    if (tono && tono->salio.load() > 0) {
        TonoMedido t;
        t.enviado_s = tono->salio.load() - primera;
        t.en_sistema_s = inicio_del_tono(mezcla.comienzo(1), t.enviado_s + 2);
        t.en_mic_s = inicio_del_tono(mezcla.comienzo(0), t.enviado_s + 2);
        if (t.en_sistema_s) t.continuidad = continuidad_del_tono(fuentes[1].original, hz_entrada, *t.en_sistema_s - desfase[1]);
        medido = t;
    }

    json por_fuente = json::object();
    for (const auto& m : medidas) {
        por_fuente[m.nombre] = informe_de_fuente(m);
        por_fuente[m.nombre]["canales"] = {0, 1};
        por_fuente[m.nombre]["puertos"] = nullptr;
    }
    const double duracion = termina - empieza;
    hecho.informe = {{"archivo", en_utf8(hecho.wav.filename())},
                     {"inicio", inicio},
                     {"estado", "completa"},
                     {"fecha", pedido.hora("%Y-%m-%dT%H:%M:%S")},
                     {"modo", modo},
                     {"equipo", {{"programa", pedido.programa}, {"miniaudio", ma_version_string()}}},
                     {"duracion_total_s", std::round(duracion * 1000) / 1000},
                     {"fuentes", por_fuente},
                     {"mezclador", {{"cambios", mezclador.cambios()}}},
                     {"interrupciones", interrupciones},
                     {"pruebas", pruebas_de_captura(medidas, duracion, pedido.umbral_dbfs, wav.muestras(),
                                                    mezcla.saturadas(), medido)},
                     {"sha256_wav", sha256_de(hecho.wav)},
                     {"consentimiento", pedido.consentimiento}};
    anotar(hecho.informe_en, hecho.informe);
    return hecho;
}

void previsualizar(const PedidoDePrevia& pedido) {
    Aparatos aparatos;
    const Elegidos elegidos = elegir(aparatos.contexto.dispositivos(), pedido.mic, pedido.sistema);
    Fuente(&fuentes)[2] = aparatos.fuentes;
    fuentes[0].abrir(aparatos.contexto, "mic", elegidos.destinos[0].id, elegidos.destinos[0].nombre);
    fuentes[1].abrir(aparatos.contexto, "sistema", elegidos.destinos[1].id, elegidos.destinos[1].nombre);
    std::unique_ptr<Tono> silencio;
#ifdef _WIN32
    // Como al grabar: el «loopback» no entrega nada si la salida no suena.
    silencio = std::make_unique<Tono>();
    silencio->abrir(aparatos.contexto);
#endif
    for (auto& f : fuentes) f.arrancar();
    for (auto& f : fuentes) {
        const std::lock_guard<std::mutex> guardia(f.candado);
        f.desde = reloj();
    }
    if (pedido.abrio)
        for (std::size_t i = 0; i < 2; ++i) pedido.abrio(i, elegidos.destinos[i].nombre);
    double suma2[2] = {0, 0}, pico[2] = {0, 0};
    std::uint64_t cuenta[2] = {0, 0};
    const double empezo = reloj();
    double contado = empezo;
    while (!pedido.cortar()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        for (std::size_t i = 0; i < 2; ++i) {
            for (const float x : fuentes[i].vaciar()) {
                suma2[i] += static_cast<double>(x) * x;
                pico[i] = std::max(pico[i], std::fabs(static_cast<double>(x)));
                ++cuenta[i];
            }
        }
        const double ahora = reloj();
        if (ahora - contado < 0.1) continue;
        contado = ahora;
        Niveles n;
        n.segundos = ahora - empezo;
        for (std::size_t i = 0; i < 2; ++i) {
            const double rms = cuenta[i] ? std::sqrt(suma2[i] / static_cast<double>(cuenta[i])) : 0.0;
            n.rms[i] = n.entrada_rms[i] = rms;
            n.pico[i] = n.entrada_pico[i] = pico[i];
            suma2[i] = pico[i] = 0;
            cuenta[i] = 0;
        }
        if (pedido.medir) pedido.medir(n);
    }
    for (auto& f : fuentes) f.cerrar();
}

}  // namespace taqui::audio
