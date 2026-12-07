#include "flujo/reuniones.h"

#include <algorithm>
#include <system_error>

#include "flujo/lectura.h"
#include "nucleo/contrato.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

std::string en_utf8(const fs::path& ruta) {
    const auto texto = ruta.u8string();
    return {texto.begin(), texto.end()};
}

/// El archivo si existe y es un objeto JSON; si no, un objeto vacío.
json objeto_o_nada(const fs::path& ruta) {
    try {
        json datos = leer_json(ruta);
        if (datos.is_object()) return datos;
    } catch (const ErrorLectura&) {
    }
    return json::object();
}

std::string texto(const json& objeto, const char* clave) {
    const auto it = objeto.find(clave);
    return it != objeto.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::optional<double> numero(const json& objeto, const char* clave) {
    const auto it = objeto.find(clave);
    if (it == objeto.end() || !it->is_number()) return std::nullopt;
    return it->get<double>();
}

/// El nombre del primer audio importado, sin su extensión.
std::string nombre_del_audio(const json& ingesta) {
    const auto fuentes = ingesta.find("fuentes");
    if (fuentes == ingesta.end() || !fuentes->is_array() || fuentes->empty() || !fuentes->front().is_object()) return {};
    const std::string original = texto(fuentes->front(), "nombre_original");
    return en_utf8(fs::path(std::u8string(original.begin(), original.end())).stem());
}

Estado estado_de(const fs::path& carpeta) {
    const json trabajo = objeto_o_nada(carpeta / "workflow.json");
    const std::string anotado = texto(trabajo, "estado");
    if (trabajo.contains("audio_borrado")) {
        try {
            leer_reunion(carpeta);  // comprueba que sea la que había al borrar
            return Estado::sin_audio;
        } catch (const std::exception&) {
            return Estado::ilegible;
        }
    }
    std::error_code error;
    if (fs::is_regular_file(carpeta / "transcription.json", error)) {
        try {
            if (!nucleo::violaciones_completado(leer_json(carpeta / "transcription.json")).empty())
                return Estado::ilegible;
        } catch (const ErrorLectura&) {
            return Estado::ilegible;
        }
        return anotado == "esperando_identificacion" ? Estado::faltan_nombres : Estado::completada;
    }
    if (anotado == "fallido") return Estado::fallida;
    if (anotado == "cancelado") return Estado::cancelada;
    if (anotado == "pendiente") return Estado::sin_transcripcion;
    return Estado::sin_terminar;
}

}  // namespace

std::vector<Reunion> listar_reuniones(const fs::path& carpeta) {
    std::vector<Reunion> reuniones;
    std::error_code error;
    for (fs::directory_iterator it(carpeta, error), fin; !error && it != fin; it.increment(error)) {
        const fs::path& sub = it->path();
        std::error_code ignorado;
        if (!fs::is_regular_file(sub / "workflow.json", ignorado) &&
            !fs::is_regular_file(sub / "transcription.json", ignorado))
            continue;
        const json ingesta = objeto_o_nada(sub / "ingesta.json");
        const json meta = objeto_o_nada(sub / "transcription.meta.json");
        std::string nombre = nombre_del_audio(ingesta);
        if (nombre.empty()) nombre = en_utf8(sub.filename());
        auto duracion = numero(meta, "duracion_audio_s");
        if (!duracion) duracion = numero(ingesta, "duracion_s");
        const Estado estado = estado_de(sub);
        const json trabajo = objeto_o_nada(sub / "workflow.json");
        const bool inconclusa = estado == Estado::sin_transcripcion || estado == Estado::sin_terminar ||
                                estado == Estado::fallida || estado == Estado::cancelada;
        const bool propia = numero(trabajo, "version") == 2.0 && !trabajo.contains("audio_borrado");
        const bool con_audio = propia && (estado == Estado::completada || estado == Estado::faltan_nombres);
        const bool cortado = numero(trabajo, "version") == 2.0 && estado == Estado::sin_audio &&
                             trabajo["audio_borrado"].is_object() &&
                             trabajo["audio_borrado"].value("completo", json()) == false;
        reuniones.push_back({sub, std::move(nombre), texto(meta, "fecha"), duracion, estado, inconclusa && propia,
                             texto(trabajo, "etapa"), texto(trabajo, "error"),
                             con_audio, con_audio || cortado});
    }
    std::sort(reuniones.begin(), reuniones.end(),
              [](const Reunion& a, const Reunion& b) { return a.carpeta < b.carpeta; });
    return reuniones;
}

}  // namespace taqui::flujo
