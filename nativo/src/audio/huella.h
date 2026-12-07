#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "audio/errores.h"

namespace taqui::audio {

/// El SHA-256 de un archivo, en hexadecimal y minúsculas.
std::string sha256_de(const std::filesystem::path& ruta);

/// El SHA-256 de unos bytes.
std::string sha256_de_bytes(std::string_view bytes);

}  // namespace taqui::audio
