// Correr otro programa y quedarse con lo que dice.
#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "motores/errores.h"

namespace taqui::motores {

struct Corrida {
    int codigo = 0;
    std::string salida, errores;
};

/// Corre `argumentos` (el primero es el programa) y espera. `al_leer` recibe cada tanda de su salida estándar y
/// `variables` («NOMBRE=valor») se suman a su entorno. Si `cancelar` devuelve verdadero, lo apaga y lanza `Cancelado`.
/// Lanza `ErrorMotor` si no se puede ejecutar.
Corrida correr_programa(const std::vector<std::string>& argumentos, const std::function<bool()>& cancelar,
                        const std::function<void(std::string_view)>& al_leer = {},
                        const std::vector<std::string>& variables = {});

/// El final de lo que dijo un programa, que es donde suele estar el motivo.
std::string ultimo_dicho(const std::string& dicho);

}  // namespace taqui::motores
