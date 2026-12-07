#pragma once

#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::nucleo {

/// Todas las violaciones de `diarization.json`, cada una con su ubicación. Vacía si es válido.
std::vector<std::string> violaciones_diarizacion(const nlohmann::json& datos, double duracion_s);

/// Todas las violaciones de `asr.json`. Un fin puede pasarse del audio hasta un segundo.
std::vector<std::string> violaciones_asr(const nlohmann::json& datos, double duracion_s);

/// Todas las violaciones de `transcription.json`, en el formato actual o en el anterior (sin `timing` ni `source`).
/// Con `asr` (un `asr.json` ya válido) comprueba además que las filas partan su texto sin cambiarlo y que los
/// tiempos salgan de ahí. La duración puede ser infinita si no se conoce, siempre que no se pase `asr`.
std::vector<std::string> violaciones_transcripcion(const nlohmann::json& datos, double duracion_s,
                                                   const std::set<std::string>& etiquetas,
                                                   const nlohmann::json* asr = nullptr);

/// Por qué una `transcription.json` no sirve para dar una reunión por completada. Vacía si la app la puede leer:
/// tiene intervenciones y, en el formato actual, cumple el contrato. No lee archivos ni compara SHA-256.
std::vector<std::string> violaciones_completado(const nlohmann::json& datos);

/// Todas las violaciones de `speakers.json`: una ficha por cada etiqueta de la diarización.
std::vector<std::string> violaciones_speakers(const nlohmann::json& datos, double duracion_s,
                                              const std::set<std::string>& etiquetas);

}  // namespace taqui::nucleo
