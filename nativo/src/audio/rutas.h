#pragma once

#include <filesystem>
#include <string>

namespace taqui::audio {

/// Una ruta como texto UTF-8, en cualquier sistema.
inline std::string en_utf8(const std::filesystem::path& ruta) {
    const auto texto = ruta.u8string();
    return {texto.begin(), texto.end()};
}

/// Igual, con «/» como separador en todos los sistemas: para lo que se escribe en los JSON que comparten las etapas.
inline std::string en_utf8_con_barras(const std::filesystem::path& ruta) {
    const auto texto = ruta.generic_u8string();
    return {texto.begin(), texto.end()};
}

inline std::filesystem::path desde_utf8(const std::string& texto) {
    return std::filesystem::path(std::u8string(texto.begin(), texto.end()));
}

}  // namespace taqui::audio
