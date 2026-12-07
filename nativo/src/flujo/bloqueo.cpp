// Como `_exclusivo` de src/pipeline/ejecucion.py: un bloqueo del sistema operativo sobre `.workflow.lock`.
#include "flujo/bloqueo.h"

#include <system_error>

#include "audio/rutas.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;

constexpr const char* ocupada = "Otra ejecución está usando esta reunión.";

}  // namespace

Bloqueo::Bloqueo(const fs::path& reunion) {
    std::error_code error;
    fs::create_directories(reunion, error);
    const fs::path ruta = reunion / ".workflow.lock";
    const auto imposible = [&] { return ErrorFlujo("No se pudo abrir " + audio::en_utf8(ruta) + "."); };
#ifdef _WIN32
    const HANDLE archivo = CreateFileW(ruta.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (archivo == INVALID_HANDLE_VALUE) throw imposible();
    OVERLAPPED primero{};  // el byte 0, como msvcrt.locking
    if (!LockFileEx(archivo, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &primero)) {
        CloseHandle(archivo);
        throw ErrorFlujo(ocupada);
    }
    archivo_ = reinterpret_cast<std::intptr_t>(archivo);
#else
    const int archivo = ::open(ruta.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (archivo < 0) throw imposible();
    if (::flock(archivo, LOCK_EX | LOCK_NB) != 0) {
        ::close(archivo);
        throw ErrorFlujo(ocupada);
    }
    archivo_ = archivo;
#endif
}

Bloqueo::~Bloqueo() {
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(archivo_));  // cerrar suelta el bloqueo
#else
    ::close(static_cast<int>(archivo_));
#endif
}

}  // namespace taqui::flujo
