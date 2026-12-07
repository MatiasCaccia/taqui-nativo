#pragma once

#include <stdexcept>

namespace taqui::flujo {

/// No se pudo hacer lo pedido con una reunión.
struct ErrorFlujo : std::runtime_error {
    using std::runtime_error::runtime_error;
};

}  // namespace taqui::flujo
