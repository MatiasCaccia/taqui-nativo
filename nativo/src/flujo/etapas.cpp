#include "flujo/etapas.h"

#include <array>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <map>
#include <optional>
#include <mutex>
#include <thread>
#include <utility>

#include "audio/captura.h"
#include "audio/ingesta.h"
#include "audio/rutas.h"
#include "flujo/bloqueo.h"
#include "flujo/borrado.h"
#include "flujo/grabacion.h"
#include "flujo/identificacion.h"
#include "flujo/procesamiento.h"
#include "flujo/recuperacion.h"
#include "flujo/reloj.h"
#include "flujo/transcripcion.h"
#include "flujo/voces.h"
#include "motores/instalacion.h"
#include "motores/instalar.h"

#include <nlohmann/json.hpp>

#ifndef _WIN32
#include <poll.h>
#include <unistd.h>
#else
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>
#endif

namespace taqui::flujo {
namespace {

constexpr const char* uso =
    "Uso: taqui --etapa procesar --reunion <carpeta> [<audio>...] [--dispositivo auto|cpu|gpu] [--motores <carpeta>]\n"
    "     taqui --etapa grabar --salida <carpeta> [--duracion <s>] [--tono] [--mic <id> --sistema <id>]\n"
    "                          [--reunion <carpeta nueva>] [--niveles] [--controles] [--avisado <fecha>]\n"
    "     taqui --etapa dispositivos [--json]\n"
    "     taqui --etapa previa [--duracion <s>] [--mic <id> --sistema <id>]\n"
    "     taqui --etapa recuperar --reunion <carpeta nueva> <grabacion.wav>\n"
    "     taqui --etapa ingesta --reunion <carpeta> <audio>...\n"
    "     taqui --etapa fragmentos --reunion <carpeta> --salida <carpeta> [--cual <n>]\n"
    "     taqui --etapa nombres --reunion <carpeta> [--cual <n>] <ETIQUETA=Nombre>...\n"
    "     taqui --etapa nombres --reunion <carpeta> --sin-nombres\n"
    "     taqui --etapa exportar --reunion <carpeta> --salida <carpeta> [--confirmar]\n"
    "     taqui --etapa voces --reunion <carpeta> [--dispositivo auto|cpu|cuda] [--motores <carpeta>]\n"
    "     taqui --etapa transcribir --reunion <carpeta> [--dispositivo auto|cpu|gpu] [--motores <carpeta>]\n"
    "     taqui --etapa instalar [--desde <carpeta con los archivos>] [--motores <carpeta>]\n";

struct Pedido {
    std::string etapa, reunion, salida, dispositivo, motores, mic, sistema, avisado, desde;
    std::optional<double> duracion;
    bool tono = false, niveles = false, controles = false, json = false;
    std::vector<std::string> sueltos;
    std::size_t cual = 1;
    bool sin_nombres = false, confirmar = false;
};

std::optional<Pedido> entender(const std::vector<std::string>& argumentos) {
    if (argumentos.empty()) return std::nullopt;
    Pedido p;
    p.etapa = argumentos.front();
    bool con_cual = false;
    for (std::size_t i = 1; i < argumentos.size(); ++i) {
        const std::string& a = argumentos[i];
        const bool con_valor = i + 1 < argumentos.size();
        if (a == "--reunion" && con_valor) {
            p.reunion = argumentos[++i];
        } else if (a == "--salida" && con_valor) {
            p.salida = argumentos[++i];
        } else if (a == "--cual" && con_valor) {
            const std::string& n = argumentos[++i];
            const auto [fin, error] = std::from_chars(n.data(), n.data() + n.size(), p.cual);
            if (error != std::errc() || fin != n.data() + n.size() || p.cual == 0) return std::nullopt;
            con_cual = true;
        } else if (a == "--mic" && con_valor) {
            p.mic = argumentos[++i];
        } else if (a == "--sistema" && con_valor) {
            p.sistema = argumentos[++i];
        } else if (a == "--duracion" && con_valor) {
            const std::string& n = argumentos[++i];
            double s = 0;
            const auto [fin, error] = std::from_chars(n.data(), n.data() + n.size(), s);
            if (error != std::errc() || fin != n.data() + n.size() || !(s > 0)) return std::nullopt;
            p.duracion = s;
        } else if (a == "--avisado" && con_valor) {
            p.avisado = argumentos[++i];
        } else if (a == "--niveles") {
            p.niveles = true;
        } else if (a == "--controles") {
            p.controles = true;
        } else if (a == "--json") {
            p.json = true;
        } else if (a == "--tono") {
            p.tono = true;
        } else if (a == "--dispositivo" && con_valor) {
            p.dispositivo = argumentos[++i];
        } else if (a == "--motores" && con_valor) {
            p.motores = argumentos[++i];
        } else if (a == "--desde" && con_valor) {
            p.desde = argumentos[++i];
        } else if (a == "--sin-nombres") {
            p.sin_nombres = true;
        } else if (a == "--confirmar") {
            p.confirmar = true;
        } else if (a.starts_with("--")) {
            return std::nullopt;
        } else {
            p.sueltos.push_back(a);
        }
    }
    const bool de_captura = p.etapa == "grabar" || p.etapa == "dispositivos" || p.etapa == "previa";
    const bool de_grabar = p.niveles || p.controles || !p.avisado.empty();
    if (!p.desde.empty() && p.etapa != "instalar") return std::nullopt;
    if (p.etapa == "instalar") {
        const bool nada_mas = p.sueltos.empty() && p.reunion.empty() && p.salida.empty() && p.dispositivo.empty() &&
                              !con_cual && !p.sin_nombres && !p.confirmar && !p.duracion && !p.tono && !de_grabar && !p.json &&
                              p.mic.empty() && p.sistema.empty();
        return nada_mas ? std::optional<Pedido>(std::move(p)) : std::nullopt;
    }
    if (!de_captura && (p.duracion || p.tono || de_grabar || p.json || !p.mic.empty() || !p.sistema.empty())) return std::nullopt;
    if (de_captura) {
        const bool nada_mas = p.sueltos.empty() && p.dispositivo.empty() && p.motores.empty() &&
                              !con_cual && !p.sin_nombres && !p.confirmar;
        const bool sin_grabar = p.salida.empty() && p.reunion.empty() && !de_grabar && !p.tono;
        const bool bien = p.etapa == "grabar"
                              ? !p.salida.empty() && p.mic.empty() == p.sistema.empty() && !p.json
                          : p.etapa == "previa"
                              ? sin_grabar && p.mic.empty() == p.sistema.empty() && !p.json
                              : sin_grabar && !p.duracion && p.mic.empty() && p.sistema.empty();
        return nada_mas && bien ? std::optional<Pedido>(std::move(p)) : std::nullopt;
    }
    bool bien = !p.reunion.empty() && (!p.confirmar || p.etapa == "exportar");
    const bool con_motor = p.etapa == "voces" || p.etapa == "transcribir" || p.etapa == "procesar";
    if (!con_motor) bien = bien && p.dispositivo.empty() && p.motores.empty();
    if (con_motor) {
        const char* placa = p.etapa == "voces" ? "cuda" : "gpu";  // speakrs usa CUDA; whisper.cpp, Vulkan
        bien = bien && (p.etapa == "procesar" || p.sueltos.empty()) && p.salida.empty() && !con_cual && !p.sin_nombres &&
               (p.dispositivo.empty() || p.dispositivo == "auto" || p.dispositivo == "cpu" || p.dispositivo == placa);
    } else if (p.etapa == "ingesta")
        bien = bien && !p.sueltos.empty() && p.salida.empty() && !con_cual && !p.sin_nombres;
    else if (p.etapa == "recuperar")
        bien = bien && p.sueltos.size() == 1 && p.salida.empty() && !con_cual && !p.sin_nombres;
    else if (p.etapa == "fragmentos" || p.etapa == "exportar")
        bien = bien && p.sueltos.empty() && !p.salida.empty() && !p.sin_nombres && (p.etapa == "fragmentos" || !con_cual);
    else if (p.etapa == "nombres")
        bien = bien && p.salida.empty() && p.sin_nombres == p.sueltos.empty();
    else
        bien = false;
    if (p.etapa == "nombres")
        for (const auto& s : p.sueltos) bien = bien && s.find('=') != std::string::npos && s.front() != '=';
    return bien ? std::optional<Pedido>(std::move(p)) : std::nullopt;
}

std::string segundos(double s) {
    char texto[32];
    std::snprintf(texto, sizeof texto, "%.1f s", s);
    return texto;
}

void importar(const Pedido& p, std::ostream& salida) {
    std::vector<std::filesystem::path> fuentes;
    for (const auto& s : p.sueltos) fuentes.push_back(audio::desde_utf8(s));
    const auto manifiesto = audio::ingestar(fuentes, audio::desde_utf8(p.reunion));
    salida << "audio.wav de " << segundos(manifiesto["duracion_s"].get<double>()) << ", de " << fuentes.size()
           << " archivo(s), en " << p.reunion << "\n";
}

void escuchar(const Pedido& p, std::ostream& salida) {
    const auto escritos = escribir_fragmentos(audio::desde_utf8(p.reunion), audio::desde_utf8(p.salida), p.cual);
    for (const auto& e : escritos) {
        const auto& f = e.voz.fragmentos[e.numero - 1];
        salida << e.voz.etiqueta << " · habla " << segundos(nucleo::segundos(e.voz.tiempo_habla)) << " · fragmento "
               << e.numero << " de " << e.voz.fragmentos.size() << ", desde "
               << segundos(nucleo::segundos(f.intervalo.ini)) << " hasta " << segundos(nucleo::segundos(f.intervalo.fin))
               << "\n";
        if (f.superpuesto) salida << "  Aviso: esta voz nunca habla sola; se oye otra.\n";
        if (f.texto_incierto) salida << "  Aviso: el texto puede no coincidir del todo con lo que se oye.\n";
        salida << "  " << f.texto << "\n  " << audio::en_utf8(e.archivo) << "\n";
    }
    if (escritos.empty()) salida << "La reunión no tiene voces separadas.\n";
}

void nombrar(const Pedido& p, std::ostream& salida) {
    std::optional<std::map<std::string, std::string>> escritos;
    if (!p.sin_nombres) {
        escritos.emplace();
        for (const auto& s : p.sueltos) {
            const auto igual = s.find('=');
            (*escritos)[s.substr(0, igual)] = s.substr(igual + 1);
        }
    }
    const auto reunion = audio::desde_utf8(p.reunion);
    guardar_nombres(reunion, escritos, p.cual);
    anotar_asociacion(reunion);
    salida << (p.sin_nombres ? "Transcripción guardada sin nombres en " : "Nombres guardados en ") << p.reunion << "\n";
}

volatile std::sig_atomic_t corte_pedido = 0;

extern "C" void pedir_corte(int) { corte_pedido = 1; }

/// Mientras vive, Ctrl+C o un pedido de terminar no matan a taqui: se corta la etapa, que apaga lo que haya lanzado.
/// En Windows, además: Ctrl+Pausa (que es como `reproc` le pide terminar a un hijo) y, si la ventana lo pide con
/// `TAQUI_CORTE_POR_ENTRADA`, que le cierren la entrada.
struct EscuchaDeCorte {
    void (*interrumpir)(int);
    void (*terminar)(int);
#ifdef SIGBREAK
    void (*pausa)(int);
#endif
    EscuchaDeCorte() {
        corte_pedido = 0;
        interrumpir = std::signal(SIGINT, pedir_corte);
        terminar = std::signal(SIGTERM, pedir_corte);
#ifdef SIGBREAK
        pausa = std::signal(SIGBREAK, pedir_corte);
#endif
#ifdef _WIN32
        if (!motores::variable("TAQUI_CORTE_POR_ENTRADA").empty()) {
            cortar_cuando_se_cierre_la_entrada([] { corte_pedido = 1; });
            // Que no la hereden los procesos que lance: sus entradas van a NUL, verían el cierre de inmediato y se cancelarían
            // solos. Los corta quien los lanzó.
            _putenv_s("TAQUI_CORTE_POR_ENTRADA", "");
        }
#endif
    }
    ~EscuchaDeCorte() {
        std::signal(SIGINT, interrumpir);
        std::signal(SIGTERM, terminar);
#ifdef SIGBREAK
        std::signal(SIGBREAK, pausa);
#endif
    }
};

void separar(const Pedido& p, std::ostream& salida) {
    const EscuchaDeCorte escucha;
    OpcionesVoces opciones;
    opciones.motores = p.motores.empty() ? motores::motores_por_defecto() : audio::desde_utf8(p.motores);
    if (!p.dispositivo.empty()) opciones.dispositivo = p.dispositivo;
    opciones.cancelar = [] { return corte_pedido != 0; };
    opciones.avisar = [&](const std::string& aviso) { salida << aviso << std::endl; };
    const auto s = separar_voces(audio::desde_utf8(p.reunion), opciones);
    salida << s.voces << " voces en " << s.intervenciones << " intervenciones, en " << s.dispositivo << " y en "
           << segundos(s.tiempo_s) << "; guardado en " << p.reunion << "\n";
}

void pasar_a_texto(const Pedido& p, std::ostream& salida) {
    OpcionesTranscripcion opciones;
    opciones.motores = p.motores.empty() ? motores::motores_por_defecto() : audio::desde_utf8(p.motores);
    if (!p.dispositivo.empty()) opciones.dispositivo = p.dispositivo;
    opciones.avisar = [&](const std::string& aviso) { salida << aviso << std::endl; };
    int dicho = -1;
    opciones.avance = [&](int porcentaje) {
        if (porcentaje == dicho) return;
        dicho = porcentaje;
        salida << linea_de_avance(porcentaje) << std::endl;
    };
    const auto t = transcribir(audio::desde_utf8(p.reunion), opciones);
    salida << t.palabras << " palabras en " << t.segmentos << " segmentos, en " << t.dispositivo << " y en "
           << segundos(t.tiempo_s) << "; guardado en " << p.reunion << "\n";
}

/// Baja los motores y modelos (o los trae de una carpeta) y comprueba cada uno. Sin red después de esto.
void instalar_motores(const Pedido& p, std::ostream& salida) {
    const EscuchaDeCorte escucha;
    motores::OpcionesInstalacion opciones;
    opciones.motores = p.motores.empty() ? motores::motores_por_defecto() : audio::desde_utf8(p.motores);
    if (!p.desde.empty()) opciones.desde = audio::desde_utf8(p.desde);
    opciones.cancelar = [] { return corte_pedido != 0; };
    opciones.decir = [&](const std::string& linea) { salida << linea << std::endl; };
    const auto hecho = motores::instalar(motores::paquetes_de_taqui(), opciones);
    salida << "Listo en " << audio::en_utf8(opciones.motores) << ": " << hecho.puestos << " archivo(s) puestos, " << hecho.ya_estaban
           << " que ya estaban. Desde ahora taqui no necesita red.\n";
}

/// Si lo llamó otro `taqui`, o la ventana, y ese muere, que no siga solo. Solo Linux.
void morir_con_el_padre() {
#ifdef __linux__
    if (!motores::variable("TAQUI_HIJO").empty()) prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
}

/// Antes de crear nada, que estén los motores: si no, se importaría el audio para recién fallar en la segunda etapa.
void exigir_motores(const std::filesystem::path& carpeta) {
    const auto faltan = motores::faltantes(motores::paquetes_de_taqui(), carpeta);
    if (faltan.empty()) return;
    std::string lista;
    for (std::size_t i = 0; i < faltan.size() && i < 3; ++i) lista += (i ? ", " : "") + faltan[i];
    if (faltan.size() > 3) lista += " y " + std::to_string(faltan.size() - 3) + " más";
    throw motores::ErrorMotor("modelo", "Faltan archivos de los motores en " + audio::en_utf8(carpeta) + ": " + lista +
                                            ". Se instalan una vez con «taqui --etapa instalar» (con --desde <carpeta> si ya los tenés).");
}

void de_punta_a_punta(const Pedido& p, std::ostream& salida) {
    morir_con_el_padre();
    const EscuchaDeCorte escucha;
    OpcionesProceso opciones;
    exigir_motores(p.motores.empty() ? motores::motores_por_defecto() : audio::desde_utf8(p.motores));
    for (const auto& s : p.sueltos) opciones.fuentes.push_back(audio::desde_utf8(s));
    opciones.motores = p.motores.empty() ? motores::motores_por_defecto() : audio::desde_utf8(p.motores);
    if (!p.dispositivo.empty()) opciones.dispositivo = p.dispositivo;
    opciones.cancelar = [] { return corte_pedido != 0; };
    opciones.decir = [&](const std::string& linea) { salida << linea << std::endl; };
    opciones.correr = en_otro_proceso(programa_propio());
    procesar(audio::desde_utf8(p.reunion), opciones);
    salida << "Listo: la transcripción está en " << p.reunion << ". Para ponerles nombre a las voces: --etapa fragmentos "
           << "y --etapa nombres.\n";
}

/// Sin `--confirmar` solo muestra qué haría.
void exportar(const Pedido& p, std::ostream& salida) {
    const auto reunion = audio::desde_utf8(p.reunion);
    const auto quedan = [&](const std::vector<Conservado>& conservados) {
        for (const auto& c : conservados) salida << "  " << c.archivo << " (" << c.motivo << ")\n";
    };
    if (!p.confirmar) {
        const PlanDeBorrado plan = vista_previa_borrado(reunion);
        salida << "Se borraría:\n";
        for (const auto& a : plan.a_borrar) salida << "  " << a.archivo << "\n";
        if (!plan.conservados.empty()) salida << "Quedaría:\n";
        quedan(plan.conservados);
        salida << "No se tocó nada. Para exportar la transcripción a " << p.salida
               << " y borrar, repetí con --confirmar. No se puede deshacer.\n";
        return;
    }
    const Borrado hecho = exportar_y_borrar_audio(reunion, audio::desde_utf8(p.salida));
    for (const auto& ruta : hecho.exportados) salida << "Transcripción exportada a " << audio::en_utf8(ruta) << "\n";
    salida << "Borrados:\n";
    for (const auto& a : hecho.borrados) salida << "  " << a.archivo << "\n";
    if (!hecho.conservados.empty()) salida << "Quedaron:\n";
    quedan(hecho.conservados);
}

void listar_dispositivos(const Pedido& p, std::ostream& salida) {
    if (p.json) {
        nlohmann::json lista = nlohmann::json::array();
        for (const auto& d : audio::dispositivos_de_audio())
            lista.push_back({{"id", d.id}, {"nombre", d.nombre}, {"entrada", d.entrada}, {"predeterminado", d.predeterminado}});
        salida << lista.dump() << std::endl;
        return;
    }
    for (const auto& d : audio::dispositivos_de_audio())
        salida << (d.entrada ? "entrada" : "salida ") << (d.predeterminado ? " * " : "   ") << d.id << "  (" << d.nombre
               << ")\n";
}

/// Los cambios del mezclador y de equipos que van llegando por la entrada, sin esperar a que haya. Solo donde se graba.
class OrdenesPorLaEntrada {
public:
    std::vector<audio::Orden> leer() {
        std::vector<audio::Orden> ordenes;
#ifdef _WIN32
        // No se puede mirar la entrada sin esperar: la lee el hilo que vigila el cierre (ver `cortar_cuando_se_cierre_la_entrada`).
        pendiente_ += leido_de_la_entrada();
#else
        pollfd entrada{0, POLLIN, 0};
        while (abierta_ && poll(&entrada, 1, 0) > 0) {
            char tanda[256];
            const auto n = read(0, tanda, sizeof tanda);
            if (n <= 0)
                abierta_ = false;
            else
                pendiente_.append(tanda, static_cast<std::size_t>(n));
        }
#endif
        for (auto fin = pendiente_.find('\n'); fin != std::string::npos; fin = pendiente_.find('\n')) {
            const std::string linea = pendiente_.substr(0, fin);
            if (const auto orden = entender_orden(linea))
                ordenes.push_back(*orden);
            else if (const auto equipos = entender_equipos(linea))
                equipos_ = equipos;  // vale el último pedido
            pendiente_.erase(0, fin + 1);
        }
        return ordenes;
    }

    /// El último cambio de equipos que llegó con `leer`, si no se lo llevaron ya.
    std::optional<std::array<std::string, 2>> equipos() { return std::exchange(equipos_, std::nullopt); }

private:
    std::string pendiente_;
    std::optional<std::array<std::string, 2>> equipos_;
    bool abierta_ = true;
};

/// Graba hasta Ctrl+C o la duración pedida, y anota la grabación como propia.
void grabar(const Pedido& p, std::ostream& salida) {
#ifdef SIGPIPE
    // Si la ventana desaparece, escribirle no tiene que cortar el guardado de lo grabado.
    std::signal(SIGPIPE, SIG_IGN);
#endif
    morir_con_el_padre();
    const EscuchaDeCorte escucha;
    audio::PedidoDeCaptura pedido;
    pedido.carpeta = audio::desde_utf8(p.salida);
    pedido.mic = p.mic;
    pedido.sistema = p.sistema;
    pedido.duracion_s = p.duracion;
    pedido.tono = p.tono;
    pedido.programa = "taqui";
    pedido.hora = hora_local;
    pedido.cortar = [] { return corte_pedido != 0; };
    pedido.avisar = [&](const std::string& aviso) { salida << aviso << std::endl; };
#ifdef _WIN32
    if (p.controles) cortar_cuando_se_cierre_la_entrada([] {});  // para que alguien lea las órdenes que llegan
#endif
    OrdenesPorLaEntrada entrada;
    if (p.controles) {
        pedido.ordenes = [&] { return entrada.leer(); };
        pedido.equipos = [&] { return entrada.equipos(); };  // se mira después de `ordenes`, que es quien lee
    }
    if (!p.avisado.empty()) pedido.consentimiento = consentimiento(p.avisado);
    if (p.niveles) pedido.medir = [&](const audio::Niveles& n) { salida << linea_de_niveles(n) << std::endl; };
    pedido.cambio_de_dispositivo = [&](std::size_t fuente, const std::string& dispositivo) {
        salida << linea_de_fuente(fuente, dispositivo) << std::endl;
    };
    if (!p.duracion) salida << "Ctrl+C para terminar." << std::endl;
    const auto hecho = audio::capturar(pedido);
    for (const auto& prueba : hecho.informe.at("pruebas")) {
        const bool bien = prueba.at("ok").get<bool>();
        salida << (bien ? "[OK] " : "[FALLA] ") << prueba.at("prueba").get<std::string>();
        if (!bien) salida << ": " << prueba.at("detalle").dump();
        salida << "\n";
    }
    salida << "Archivo: " << audio::en_utf8(hecho.wav) << "\n";
    registrar_grabacion(registro_de_grabaciones(), hecho.wav, hecho.informe.at("sha256_wav").get<std::string>());
    if (p.reunion.empty()) return;
    try {
        guardar_en_la_lista(audio::desde_utf8(p.reunion), hecho.wav, hecho.informe_en);
    } catch (const std::runtime_error& error) {
        throw ErrorFlujo("La grabación quedó en " + audio::en_utf8(hecho.wav) +
                         ", pero no se pudo agregar a la lista: " + error.what());
    }
    salida << "Reunión: " << p.reunion << std::endl;
}

/// Cuenta los niveles de lo que se grabaría, sin grabar, hasta Ctrl+C, la duración pedida o que la ventana la cierre.
void previa(const Pedido& p, std::ostream& salida) {
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif
    morir_con_el_padre();
    const EscuchaDeCorte escucha;
    audio::PedidoDePrevia pedido;
    pedido.mic = p.mic;
    pedido.sistema = p.sistema;
    const auto empieza = std::chrono::steady_clock::now();
    pedido.cortar = [&] {
        return corte_pedido != 0 ||
               (p.duracion && std::chrono::duration<double>(std::chrono::steady_clock::now() - empieza).count() >= *p.duracion);
    };
    pedido.medir = [&](const audio::Niveles& n) { salida << linea_de_niveles(n) << std::endl; };
    pedido.abrio = [&](std::size_t fuente, const std::string& dispositivo) {
        salida << linea_de_fuente(fuente, dispositivo) << std::endl;
    };
    audio::previsualizar(pedido);
}

/// Trae a la lista una grabación que quedó a medias.
void recuperar_grabacion(const Pedido& p, std::ostream& salida) {
    recuperar(interrumpida_en(audio::desde_utf8(p.sueltos.front())), audio::desde_utf8(p.reunion));
    salida << "Reunión: " << p.reunion << std::endl;
}

/// Una etapa que modifica la reunión, pedida a mano o como hijo de `procesar`.
void correr_sobre_la_reunion(const Pedido& p, std::ostream& salida) {
    const auto reunion = audio::desde_utf8(p.reunion);
    exigir_con_audio(reunion);
    std::optional<Bloqueo> ocupada;
    const bool es_hijo = !motores::variable("TAQUI_HIJO").empty();  // el que la llamó ya tiene la reunión
    if (!es_hijo) ocupada.emplace(reunion);
    morir_con_el_padre();
    if (p.etapa == "voces")
        separar(p, salida);
    else if (p.etapa == "transcribir")
        pasar_a_texto(p, salida);
    else if (p.etapa == "ingesta")
        importar(p, salida);
    else
        nombrar(p, salida);
}

}  // namespace

namespace {

struct LecturaDeLaEntrada {
    std::mutex candado;
    bool leyendo = false;
    std::vector<std::function<void()>> avisos;
    std::string llegado;
};

LecturaDeLaEntrada& lectura() {
    static LecturaDeLaEntrada unica;
    return unica;
}

constexpr std::size_t tope_de_lo_llegado = 64 * 1024;  // lo que nadie pide no tiene que crecer sin fin

}  // namespace

void cortar_cuando_se_cierre_la_entrada(std::function<void()> alcerrar) {
    auto& l = lectura();
    {
        const std::lock_guard<std::mutex> guardia(l.candado);
        l.avisos.push_back(std::move(alcerrar));
        if (l.leyendo) return;
        l.leyendo = true;
    }
    // Se lee con el sistema y no con `std::cin`: en Windows un hilo bloqueado en la biblioteca de C traba el cierre del proceso.
    std::thread([] {
        auto& l = lectura();
        char tanda[256];
#ifdef _WIN32
        const HANDLE entrada = GetStdHandle(STD_INPUT_HANDLE);
        const auto leer = [&]() -> long {
            DWORD leidos = 0;
            return ReadFile(entrada, tanda, sizeof tanda, &leidos, nullptr) ? static_cast<long>(leidos) : -1;
        };
#else
        const auto leer = [&]() -> long { return static_cast<long>(read(0, tanda, sizeof tanda)); };
#endif
        for (long n = leer(); n > 0; n = leer()) {
            const std::lock_guard<std::mutex> guardia(l.candado);
            l.llegado.append(tanda, static_cast<std::size_t>(n));
            if (l.llegado.size() > tope_de_lo_llegado) l.llegado.erase(0, l.llegado.size() - tope_de_lo_llegado);
        }
        std::vector<std::function<void()>> avisar;
        {
            const std::lock_guard<std::mutex> guardia(l.candado);
            avisar.swap(l.avisos);
            l.leyendo = false;
        }
        for (const auto& aviso : avisar) aviso();
    }).detach();
}

std::string leido_de_la_entrada() {
    auto& l = lectura();
    const std::lock_guard<std::mutex> guardia(l.candado);
    return std::exchange(l.llegado, {});
}

int correr_etapa(const std::vector<std::string>& argumentos, std::ostream& salida, std::ostream& errores) {
    const auto pedido = entender(argumentos);
    if (!pedido) {
        errores << uso;
        return 2;
    }
    try {
        if (pedido->etapa == "procesar")
            de_punta_a_punta(*pedido, salida);
        else if (pedido->etapa == "exportar")
            exportar(*pedido, salida);
        else if (pedido->etapa == "grabar")
            grabar(*pedido, salida);
        else if (pedido->etapa == "previa")
            previa(*pedido, salida);
        else if (pedido->etapa == "recuperar")
            recuperar_grabacion(*pedido, salida);
        else if (pedido->etapa == "dispositivos")
            listar_dispositivos(*pedido, salida);
        else if (pedido->etapa == "instalar")
            instalar_motores(*pedido, salida);
        else if (pedido->etapa == "fragmentos")
            escuchar(*pedido, salida);
        else
            correr_sobre_la_reunion(*pedido, salida);
        return 0;
    } catch (const std::runtime_error& error) {
        errores << error.what() << "\n";
        return 1;
    }
}

}  // namespace taqui::flujo
