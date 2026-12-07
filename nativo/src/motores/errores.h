#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace taqui::motores {

/// Un motor que no está como se espera o que falló. `etapa` es la que se anota en el registro de error.
struct ErrorMotor : std::runtime_error {
    std::string etapa;
    ErrorMotor(std::string en, const std::string& mensaje) : std::runtime_error(mensaje), etapa(std::move(en)) {}
};

struct Cancelado : std::runtime_error {
    Cancelado() : std::runtime_error("Cancelado.") {}
};

}  // namespace taqui::motores
