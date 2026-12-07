#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace taqui::nucleo {

/// Por qué no se pudo asociar: el paso que falló (`diarizacion`, `asr`…) y, si una entrada no cumple su contrato,
/// cada problema con su ubicación.
class ErrorAsociacion : public std::runtime_error {
public:
    ErrorAsociacion(std::string paso, const std::string& mensaje, std::vector<std::string> violaciones = {})
        : std::runtime_error(mensaje), paso_(std::move(paso)), violaciones_(std::move(violaciones)) {}

    const std::string& paso() const noexcept { return paso_; }
    const std::vector<std::string>& violaciones() const noexcept { return violaciones_; }

private:
    std::string paso_;
    std::vector<std::string> violaciones_;
};

}  // namespace taqui::nucleo
