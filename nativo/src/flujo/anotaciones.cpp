// Lo que en la app en Python hace src/pipeline/estado.py.
#include "flujo/anotaciones.h"

#include <fstream>
#include <system_error>

#include "audio/huella.h"
#include "audio/rutas.h"
#include "flujo/lectura.h"
#include "flujo/procesamiento.h"
#include "flujo/publicar.h"
#include "flujo/reloj.h"
#include "motores/speakrs.h"
#include "motores/whisper.h"
#include "nucleo/contrato.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char* nombre_estado = "workflow.json";
constexpr int version_estado = 2;

}  // namespace

json anotado(const fs::path& reunion) {
    std::ifstream archivo(reunion / nombre_estado, std::ios::binary);
    if (!archivo) return nullptr;
    json datos = json::parse(archivo, nullptr, false);
    return datos.is_object() ? datos : json::object();
}

json leer_estado(const fs::path& reunion) {
    exigir_reunion_propia(reunion);
    json datos = anotado(reunion);
    if (datos.is_null())
        return {{"version", version_estado}, {"estado", "pendiente"}, {"etapa", nullptr}, {"error", nullptr},
                {"etapas", json::object()}};
    if (!datos.contains("version") || datos["version"] != version_estado || !datos.contains("etapas") ||
        !datos["etapas"].is_object())
        throw ErrorFlujo("No se entiende el workflow.json de " + audio::en_utf8(reunion) + ".");
    return datos;
}

void publicar_estado(const fs::path& reunion, json& estado) {
    estado["actualizado"] = ahora_iso();
    escribir_juntos(reunion, {{nombre_estado, estado.dump(2, ' ', false, json::error_handler_t::replace) + "\n"}});
}

std::string huella_de(const fs::path& reunion, const std::string& nombre) {
    return audio::sha256_de(reunion / audio::desde_utf8(nombre));
}

bool integra(const fs::path& reunion, const json& estado, const char* etapa, const std::string& clave) {
    const json registro = estado["etapas"].value(etapa, json());
    if (!registro.is_object() || registro.value("clave", json()) != clave) return false;
    const json archivos = registro.value("archivos", json());
    if (!archivos.is_object() || archivos.empty()) return false;
    for (const auto& [nombre, esperada] : archivos.items()) {
        std::error_code error;
        if (!fs::is_regular_file(reunion / audio::desde_utf8(nombre), error) || esperada != huella_de(reunion, nombre))
            return false;
    }
    return true;
}

void anotar_etapa(const fs::path& reunion, json& estado, const char* etapa, const std::string& clave,
                  const std::vector<std::string>& archivos) {
    json huellas = json::object();
    for (const auto& nombre : archivos) {
        std::error_code error;
        if (!fs::is_regular_file(reunion / audio::desde_utf8(nombre), error))
            throw ErrorFlujo(std::string("La etapa ") + etapa + " no dejó " + nombre + ".");
        huellas[nombre] = huella_de(reunion, nombre);
    }
    estado["etapas"][etapa] = {{"clave", clave}, {"archivos", huellas}};
}

std::string clave_de(const json& entradas) { return audio::sha256_de_bytes(entradas.dump()); }

std::string clave_de_voces(const fs::path& reunion) {
    return clave_de({huella_de(reunion, "audio.wav"), "speakrs", motores::version_speakrs, motores::revision_modelos});
}

std::string clave_de_transcripcion(const fs::path& reunion) {
    return clave_de({huella_de(reunion, "audio.wav"), "whisper.cpp", motores::version_whisper,
                     motores::fijados_whisper().at(0).sha256});
}

std::string clave_de_asociacion(const fs::path& reunion) {
    return clave_de({huella_de(reunion, "audio.wav"), huella_de(reunion, "asr.json"),
                     huella_de(reunion, "diarization.json"), "asociacion 0.4.0"});
}

bool completada(const fs::path& reunion, const json& estado) {
    if (estado.value("estado", json()) != "completado") return false;
    try {
        const json preparar = estado["etapas"].value("preparar", json());
        return preparar.is_object() && preparar.value("clave", json()).is_string() &&
               integra(reunion, estado, "preparar", preparar["clave"].get<std::string>()) &&
               integra(reunion, estado, "voces", clave_de_voces(reunion)) &&
               integra(reunion, estado, "transcribir", clave_de_transcripcion(reunion)) &&
               integra(reunion, estado, "asociar", clave_de_asociacion(reunion)) &&
               nucleo::violaciones_completado(leer_json(reunion / "transcription.json")).empty();
    } catch (const std::runtime_error&) {  // falta un archivo o no se puede leer
        return false;
    }
}

}  // namespace taqui::flujo
