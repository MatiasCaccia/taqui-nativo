// Entrada de una reunión, como en src/ingesta/audio.py: PCM16, mono, 16 kHz y unión en el orden recibido.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/errores.h"

namespace taqui::audio {

/// Deja en `reunion` un `audio.wav`, las copias de las fuentes y el manifiesto `ingesta.json`, que devuelve.
/// FFmpeg decodifica; las fuentes no se modifican. Si falla, no queda nada de lo que esta llamada haya creado.
nlohmann::ordered_json ingestar(const std::vector<std::filesystem::path>& fuentes, const std::filesystem::path& reunion,
                                const std::string& ffmpeg = "ffmpeg");

/// El manifiesto de una reunión, comprobado contra su `audio.wav`. Lanza `ErrorAudio` si no se corresponden.
nlohmann::json validar_ingesta(const std::filesystem::path& reunion);

}  // namespace taqui::audio
