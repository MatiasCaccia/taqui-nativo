#pragma once

#include <filesystem>
#include <string_view>

namespace taqui::audio {

inline constexpr const char* falta_lugar = "No queda espacio en el disco.";

/// Queda menos de 1 MiB libre donde está `carpeta`.
bool sin_lugar(const std::filesystem::path& carpeta);

/// Escribe el archivo entero y lo asienta en disco. Falso si no se pudo; `errno` queda con el primer motivo.
bool escribir_asentado(const std::filesystem::path& ruta, std::string_view contenido);

}  // namespace taqui::audio
