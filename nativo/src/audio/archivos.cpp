#include "audio/archivos.h"

#include <cerrno>
#include <cstdio>
#include <system_error>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace taqui::audio {

bool sin_lugar(const std::filesystem::path& carpeta) {
    std::error_code error;
    const auto espacio = std::filesystem::space(carpeta, error);
    return !error && espacio.available < 1024 * 1024;
}

bool escribir_asentado(const std::filesystem::path& ruta, std::string_view contenido) {
#ifdef _WIN32
    std::FILE* archivo = nullptr;
    if (_wfopen_s(&archivo, ruta.c_str(), L"wb") != 0) archivo = nullptr;
#else
    std::FILE* archivo = std::fopen(ruta.c_str(), "wb");
#endif
    if (archivo == nullptr) return false;
    bool bien = std::fwrite(contenido.data(), 1, contenido.size(), archivo) == contenido.size() &&
                std::fflush(archivo) == 0;
#ifdef _WIN32
    bien = bien && _commit(_fileno(archivo)) == 0;
#else
    bien = bien && fsync(fileno(archivo)) == 0;
#endif
    const int motivo = errno;
    const bool cerrado = std::fclose(archivo) == 0;
    if (!bien) errno = motivo;
    return cerrado && bien;
}

}  // namespace taqui::audio
