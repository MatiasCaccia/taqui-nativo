// Lo que en la app en Python hacen src/pipeline/ejecucion.py y estado.py. `workflow.json` es la versión 2: cada etapa
// anota una clave, hecha con lo que entra, y las huellas de lo que dejó. Si las dos coinciden, no se repite.
#include "flujo/procesamiento.h"

#include <charconv>
#include <map>
#include <optional>
#include <string_view>
#include <system_error>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "audio/ingesta.h"
#include "audio/rutas.h"
#include "flujo/anotaciones.h"
#include "flujo/bloqueo.h"
#include "flujo/identificacion.h"
#include "flujo/lectura.h"
#include "motores/proceso.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

std::vector<std::string> archivos_de_asociacion(const fs::path& reunion) {
    std::vector<std::string> archivos{"transcription.json", "transcription.meta.json"};
    std::error_code error;
    if (fs::is_regular_file(reunion / "speakers.json", error)) archivos.emplace_back("speakers.json");
    return archivos;
}

/// Los nombres ya puestos, si siguen valiendo: se pusieron sobre estas mismas voces. Nada si no los hay.
std::optional<std::map<std::string, std::string>> nombres_vigentes(const fs::path& reunion) {
    try {
        if (leer_json(reunion / "transcription.meta.json").at("sha256").at("diarization.json") !=
            huella_de(reunion, "diarization.json"))
            return std::nullopt;
        std::map<std::string, std::string> nombres;
        const json fichas = leer_json(reunion / "speakers.json");
        for (const auto& [etiqueta, ficha] : fichas.items())
            if (ficha.at("name").is_string()) nombres[etiqueta] = ficha.at("name").get<std::string>();
        return nombres;
    } catch (const std::exception&) {  // no hay, o no se entienden
        return std::nullopt;
    }
}

class Procesamiento {
public:
    Procesamiento(const fs::path& reunion, const OpcionesProceso& o, json& estado)
        : reunion_(reunion), o_(o), estado_(estado) {}

    Procesado todo() {
        preparar();
        etapa("voces", clave_de_voces(reunion_), {"diarization.json", "diarization.meta.json"},
              [&] { aparte("voces", "cuda"); });
        etapa("transcribir", clave_de_transcripcion(reunion_), {"asr.json"}, [&] { aparte("transcribir", "gpu"); });
        const std::string asociacion = clave_de_asociacion(reunion_);
        if (integra(reunion_, estado_, "asociar", asociacion)) {
            reutilizada("asociar");
        } else {
            empezar("asociar");
            guardar_nombres(reunion_, nombres_vigentes(reunion_));
            terminar("asociar", asociacion, archivos_de_asociacion(reunion_));
        }
        return hecho_;
    }

    /// Las fuentes pedidas quedan anotadas: si la importación no termina, se retoma sin volver a elegirlas.
    void preparar() {
        std::vector<fs::path> fuentes = o_.fuentes;
        std::string clave;
        if (fuentes.empty()) {
            const json registro = estado_["etapas"].value("preparar", json());
            if (registro.is_object()) clave = registro.value("clave", "");
            if (clave.empty() || !integra(reunion_, estado_, "preparar", clave)) {
                for (const auto& anotada : estado_.value("fuentes", json::array()))
                    fuentes.push_back(audio::desde_utf8(anotada.get<std::string>()));
                if (fuentes.empty())
                    throw ErrorFlujo("La reunión no tiene un audio importado que siga como estaba: pasá los audios.");
            }
        } else {
            json anotadas = json::array();
            for (const auto& fuente : fuentes) anotadas.push_back(audio::en_utf8(fs::absolute(fuente)));
            estado_["fuentes"] = anotadas;
        }
        if (!fuentes.empty()) {
            json entradas = json::array();
            for (const auto& fuente : fuentes)
                entradas.push_back({audio::en_utf8(fs::absolute(fuente)), audio::sha256_de(fuente)});
            clave = clave_de(entradas);
        }
        etapa("preparar", clave, {"audio.wav", "ingesta.json"}, [&] { audio::ingestar(fuentes, reunion_); });
    }

private:
    template <class Hacer>
    void etapa(const char* nombre, const std::string& clave, const std::vector<std::string>& archivos, Hacer hacer) {
        if (integra(reunion_, estado_, nombre, clave)) return reutilizada(nombre);
        empezar(nombre);
        hacer();
        terminar(nombre, clave, archivos);
    }

    void reutilizada(const char* nombre) {
        hecho_.reutilizadas.emplace_back(nombre);
        decir(linea_de_reuso(nombre));
    }

    void empezar(const char* nombre) {
        if (o_.cancelar && o_.cancelar()) throw CorteDeProceso();
        estado_["estado"] = "procesando";
        estado_["etapa"] = nombre;
        estado_["error"] = nullptr;
        estado_["etapas"].erase(nombre);
        publicar_estado(reunion_, estado_);
        decir(linea_de_inicio(nombre));
    }

    void terminar(const char* nombre, const std::string& clave, const std::vector<std::string>& archivos) {
        anotar_etapa(reunion_, estado_, nombre, clave, archivos);
        publicar_estado(reunion_, estado_);
        hecho_.ejecutadas.emplace_back(nombre);
    }

    /// `placa` es como llama esa etapa a la GPU.
    void aparte(const char* etapa, const char* placa) {
        o_.correr({etapa, "--reunion", audio::en_utf8(reunion_), "--dispositivo",
                   o_.dispositivo == "gpu" ? placa : o_.dispositivo, "--motores", audio::en_utf8(o_.motores)},
                  o_.decir, o_.cancelar);
    }

    void decir(const std::string& linea) const {
        if (o_.decir) o_.decir(linea);
    }

    const fs::path& reunion_;
    const OpcionesProceso& o_;
    json& estado_;
    Procesado hecho_;
};

/// Hace `trabajo` sobre la reunión y anota en qué quedó: `al_terminar`, o cancelada o fallida.
template <class Trabajo>
Procesado anotando(const fs::path& reunion, const OpcionesProceso& o, const char* al_terminar, Trabajo trabajo) {
    exigir_con_audio(reunion);
    const Bloqueo ocupada(reunion);
    json estado = leer_estado(reunion);
    const auto cerrar = [&](const char* como, const json& error) {
        estado["estado"] = como;
        estado["error"] = error;
        publicar_estado(reunion, estado);
    };
    try {
        Procesamiento procesamiento(reunion, o, estado);
        Procesado hecho = trabajo(procesamiento);
        estado["etapa"] = nullptr;
        cerrar(al_terminar, nullptr);
        return hecho;
    } catch (const CorteDeProceso&) {
        cerrar("cancelado", nullptr);
        throw;
    } catch (const std::runtime_error& e) {
        if (o.cancelar && o.cancelar()) {  // lo que falló fue por el corte (por ejemplo, FFmpeg al importar)
            cerrar("cancelado", nullptr);
            throw CorteDeProceso();
        }
        try {
            cerrar("fallido", e.what());
        } catch (const ErrorFlujo&) {  // si tampoco se puede anotar, vale el primer motivo
        }
        throw ErrorFlujo(e.what());
    }
}

}  // namespace

std::string linea_de_inicio(const std::string& etapa) { return "Etapa " + etapa + "…"; }
std::string linea_de_reuso(const std::string& etapa) { return "Etapa " + etapa + ": ya estaba hecha."; }
std::string linea_de_avance(int porcentaje) { return "Avance: " + std::to_string(porcentaje) + " %"; }

Novedad entender_linea(const std::string& linea) {
    /// Lo que hay entre `antes` y `despues`, o nada si la línea no tiene esa forma.
    const auto entre = [&](std::string_view antes, std::string_view despues) -> std::string {
        if (linea.size() <= antes.size() + despues.size() || !linea.starts_with(antes) || !linea.ends_with(despues))
            return {};
        std::string medio = linea.substr(antes.size(), linea.size() - antes.size() - despues.size());
        return medio.find(' ') == std::string::npos ? medio : std::string();
    };
    if (const auto etapa = entre("Etapa ", ": ya estaba hecha."); !etapa.empty())
        return {Novedad::Tipo::ya_estaba, etapa};
    if (const auto etapa = entre("Etapa ", "…"); !etapa.empty()) return {Novedad::Tipo::empieza, etapa};
    const auto numero = entre("Avance: ", " %");
    int porcentaje = 0;
    const auto [fin, error] = std::from_chars(numero.data(), numero.data() + numero.size(), porcentaje);
    if (!numero.empty() && error == std::errc() && fin == numero.data() + numero.size())
        return {Novedad::Tipo::avance, {}, porcentaje};
    return {};
}

void exigir_reunion_propia(const fs::path& reunion) {
    const json datos = anotado(reunion);
    if (datos.is_object() && datos.value("version", json()) == 1)
        throw ErrorFlujo(
            "Esta reunión la hizo la app en Python: acá se puede leer, pero no modificar. Para procesar de nuevo usá "
            "otra carpeta.");
}

void exigir_con_audio(const fs::path& reunion) {
    exigir_reunion_propia(reunion);
    const json datos = anotado(reunion);
    if (datos.is_object() && datos.contains("audio_borrado"))
        throw ErrorFlujo(
            "El audio de esta reunión se borró: ya no se puede procesar ni identificar de nuevo. Usá otra carpeta para "
            "una reunión nueva.");
}

Procesado procesar(const fs::path& reunion, const OpcionesProceso& o) {
    if (o.dispositivo != "auto" && o.dispositivo != "cpu" && o.dispositivo != "gpu")
        throw ErrorFlujo("Dispositivo desconocido: " + o.dispositivo + " (auto, cpu o gpu).");
    return anotando(reunion, o, "completado", [](Procesamiento& p) { return p.todo(); });
}

void importar_sin_procesar(const fs::path& reunion, const std::vector<fs::path>& fuentes) {
    OpcionesProceso o;
    o.fuentes = fuentes;
    anotando(reunion, o, "pendiente", [](Procesamiento& p) {
        p.preparar();
        return Procesado{};
    });
}

void anotar_asociacion(const fs::path& reunion) {
    if (anotado(reunion).is_null()) return;
    json estado = leer_estado(reunion);
    anotar_etapa(reunion, estado, "asociar", clave_de_asociacion(reunion), archivos_de_asociacion(reunion));
    estado["estado"] = "completado";
    estado["etapa"] = nullptr;
    estado["error"] = nullptr;
    publicar_estado(reunion, estado);
}

CorrerEtapa en_otro_proceso(fs::path programa) {
    return [programa](const std::vector<std::string>& argumentos, const std::function<void(const std::string&)>& linea,
                      const std::function<bool()>& cancelar) {
        std::vector<std::string> orden{audio::en_utf8(programa), "--etapa"};
        orden.insert(orden.end(), argumentos.begin(), argumentos.end());
        std::string pendiente;
        const auto por_lineas = [&](std::string_view tanda) {
            pendiente += tanda;
            for (auto fin = pendiente.find('\n'); fin != std::string::npos; fin = pendiente.find('\n')) {
                if (linea) linea(pendiente.substr(0, fin));
                pendiente.erase(0, fin + 1);
            }
        };
        motores::Corrida corrida;
        try {
            // El hijo no tiene entrada (va a NUL): si heredara TAQUI_CORTE_POR_ENTRADA vería el cierre de inmediato y se
            // cancelaría solo. A él lo corta quien lo lanzó, con `reproc`.
            corrida = motores::correr_programa(orden, cancelar, por_lineas, {"TAQUI_HIJO=1", "TAQUI_CORTE_POR_ENTRADA="});
        } catch (const motores::Cancelado&) {
            throw CorteDeProceso();
        } catch (const motores::ErrorMotor& e) {
            throw ErrorFlujo(e.what());
        }
        if (corrida.codigo != 0)
            throw ErrorFlujo("La etapa " + argumentos.at(0) + " terminó mal (código " + std::to_string(corrida.codigo) +
                             "): " + motores::ultimo_dicho(corrida.errores));
    };
}

fs::path programa_propio() {
#ifdef _WIN32
    std::wstring ruta(32768, L'\0');
    ruta.resize(GetModuleFileNameW(nullptr, ruta.data(), static_cast<DWORD>(ruta.size())));
    return ruta;
#else
    return fs::read_symlink("/proc/self/exe");
#endif
}

}  // namespace taqui::flujo
