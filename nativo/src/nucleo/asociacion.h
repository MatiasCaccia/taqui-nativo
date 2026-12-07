#pragma once

#include <nlohmann/json.hpp>

#include "nucleo/errores.h"

namespace taqui::nucleo {

struct Asociacion {
    nlohmann::json transcripcion;  ///< el contenido de `transcription.json`
    nlohmann::json recortes_asr;   ///< lo que hubo que recortar de `asr.json`, como en `transcription.meta.json`
    nlohmann::json conteos;        ///< cómo se decidió, como en `transcription.meta.json`
};

/// Junta el texto (`asr.json`) con las voces (`diarization.json`).
/// `duracion_s` es la duración del audio, en segundos.
/// Lanza `ErrorAsociacion` si una entrada no cumple su contrato.
Asociacion asociar(const nlohmann::json& asr, const nlohmann::json& diarizacion, double duracion_s);

}  // namespace taqui::nucleo
