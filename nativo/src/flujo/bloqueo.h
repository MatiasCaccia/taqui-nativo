#pragma once

#include <cstdint>
#include <filesystem>

#include "flujo/errores.h"

namespace taqui::flujo {

/// Mientras vive, nadie más puede procesar la reunión. El sistema operativo lo suelta aunque el programa muera de golpe.
/// Usa el mismo archivo que la app en Python, `.workflow.lock`.
class Bloqueo {
public:
    explicit Bloqueo(const std::filesystem::path& reunion);  ///< lanza `ErrorFlujo` si ya está tomada
    ~Bloqueo();
    Bloqueo(const Bloqueo&) = delete;
    Bloqueo& operator=(const Bloqueo&) = delete;

private:
    std::intptr_t archivo_;
};

}  // namespace taqui::flujo
