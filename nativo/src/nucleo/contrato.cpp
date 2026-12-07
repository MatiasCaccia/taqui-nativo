// Contratos de las entradas de la asociación: mismas reglas que src/asociacion/contrato.py.
#include "nucleo/contrato.h"

#include <optional>

#include "nucleo/reglas.h"

namespace taqui::nucleo {
namespace {

using nlohmann::json;
using namespace reglas;

constexpr double margen_asr_s = 1.0;  // el mismo que admite la etapa de transcripción

/// `start` y `end` de un segmento o de una palabra de `asr.json`.
void tiempos_asr(const json& item, const std::string& lugar, double duracion_s, std::vector<std::string>& violaciones) {
    for (const char* clave : {"start", "end"}) {
        if (!item.contains(clave))
            violaciones.push_back(lugar + ": falta '" + clave + "'");
        else if (const auto valor = numero(item, clave); !valor || *valor < 0)
            violaciones.push_back(lugar + ": '" + clave + "' no es un número finito no negativo (" +
                                  escrito(item[clave]) + ")");
    }
    const auto inicio = numero(item, "start");
    const auto fin = numero(item, "end");
    if (!inicio || !fin) return;
    if (!(*inicio < *fin))
        violaciones.push_back(lugar + ": start=" + escrito(*inicio) + " no es menor que end=" + escrito(*fin));
    if (*fin > duracion_s + margen_asr_s)
        violaciones.push_back(lugar + ": end=" + escrito(*fin) + " supera la duración del audio (" + escrito(duracion_s) +
                              " s) más el margen de " + escrito(margen_asr_s) + " s");
}

void palabra_asr(const json& palabra, const std::string& lugar, double duracion_s, std::vector<std::string>& violaciones) {
    if (!palabra.is_object()) {
        violaciones.push_back(lugar + ": no es un objeto");
        return;
    }
    tiempos_asr(palabra, lugar, duracion_s, violaciones);
    if (!texto_con_contenido(palabra, "word")) violaciones.push_back(lugar + ": 'word' falta o está vacía");
}

void segmento_asr(const json& segmento, const std::string& lugar, double duracion_s,
                  std::vector<std::string>& violaciones) {
    if (!segmento.is_object()) {
        violaciones.push_back(lugar + ": no es un objeto");
        return;
    }
    // Un segmento sin intervalo representable lleva los dos extremos nulos.
    const bool sin_intervalo = segmento.contains("start") && segmento.contains("end") && segmento["start"].is_null() &&
                               segmento["end"].is_null();
    if (!sin_intervalo) tiempos_asr(segmento, lugar, duracion_s, violaciones);
    if (!texto_con_contenido(segmento, "text")) violaciones.push_back(lugar + ": 'text' falta o está vacío");
    if (!segmento.contains("words") || !segmento["words"].is_array()) {
        violaciones.push_back(lugar + ": 'words' falta o no es una lista");
        return;
    }
    const json& palabras = segmento["words"];
    for (std::size_t j = 0; j < palabras.size(); ++j)
        palabra_asr(palabras[j], lugar + ".words[" + std::to_string(j) + "]", duracion_s, violaciones);
}

}  // namespace

std::vector<std::string> violaciones_asr(const json& datos, double duracion_s) {
    if (!datos.is_object()) return {"raíz: no es un objeto JSON"};
    std::vector<std::string> violaciones;
    if (!texto_con_contenido(datos, "language")) violaciones.emplace_back("raíz: 'language' falta o está vacío");
    if (!datos.contains("segments") || !datos["segments"].is_array()) {
        violaciones.emplace_back("raíz: 'segments' falta o no es una lista");
        return violaciones;
    }
    const json& segmentos = datos["segments"];
    for (std::size_t i = 0; i < segmentos.size(); ++i)
        segmento_asr(segmentos[i], "segments[" + std::to_string(i) + "]", duracion_s, violaciones);
    return violaciones;
}

std::vector<std::string> violaciones_diarizacion(const json& datos, double duracion_s) {
    if (!datos.is_object()) return {"raíz: no es un objeto JSON"};
    std::vector<std::string> violaciones;
    campos_no_permitidos(datos, {"segments"}, "raíz", violaciones);
    if (!datos.contains("segments")) {
        violaciones.emplace_back("raíz: falta 'segments'");
        return violaciones;
    }
    const json& segmentos = datos["segments"];
    if (!segmentos.is_array()) {
        violaciones.emplace_back("raíz: 'segments' no es una lista");
        return violaciones;
    }

    std::optional<double> inicio_previo;
    for (std::size_t i = 0; i < segmentos.size(); ++i) {
        const std::string lugar = "segments[" + std::to_string(i) + "]";
        const json& segmento = segmentos[i];
        if (!segmento.is_object()) {
            violaciones.push_back(lugar + ": no es un objeto");
            continue;
        }
        campos_no_permitidos(segmento, {"start", "end", "speaker"}, lugar, violaciones);
        for (const char* clave : {"end", "speaker", "start"})
            if (!segmento.contains(clave)) violaciones.push_back(lugar + ": falta '" + clave + "'");
        const auto inicio = numero(segmento, "start");
        const auto fin = numero(segmento, "end");
        for (const char* clave : {"start", "end"})
            if (segmento.contains(clave) && !numero(segmento, clave))
                violaciones.push_back(lugar + ": '" + clave + "' no es un número finito (" + escrito(segmento[clave]) + ")");
        if (segmento.contains("speaker") && !texto_con_contenido(segmento, "speaker"))
            violaciones.push_back(lugar + ": 'speaker' vacío o no es texto (" + escrito(segmento["speaker"]) + ")");
        if (inicio && fin) {
            if (*inicio < 0) violaciones.push_back(lugar + ": start=" + escrito(*inicio) + " es negativo");
            if (!(*inicio < *fin))
                violaciones.push_back(lugar + ": start=" + escrito(*inicio) + " no es menor que end=" + escrito(*fin));
            if (*fin > duracion_s)
                violaciones.push_back(lugar + ": end=" + escrito(*fin) + " supera la duración del audio (" +
                                      escrito(duracion_s) + " s)");
        }
        if (inicio) {
            if (inicio_previo && *inicio < *inicio_previo)
                violaciones.push_back(lugar + ": start=" + escrito(*inicio) + " rompe el orden por start (anterior " +
                                      escrito(*inicio_previo) + ")");
            inicio_previo = inicio;
        }
    }
    return violaciones;
}

}  // namespace taqui::nucleo
