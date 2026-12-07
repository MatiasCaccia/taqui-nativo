#pragma once

#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::oraculo {

/// La función que se está validando: tiene la forma de `nucleo::asociar`.
using Generador =
    std::function<nlohmann::json(const nlohmann::json& asr, const nlohmann::json& diarizacion, double duracion_s)>;

constexpr int bien = 0;
constexpr int retroceso = 1;    ///< algo que estaba anotado como idéntico dejó de serlo
constexpr int error_arnes = 2;  ///< no se pudo comparar: el resultado no significa nada

/// Compara lo que produce `generar` con las transcripciones congeladas.
/// `argumentos` son los de la línea de comandos, sin el nombre del programa.
int ejecutar(const std::vector<std::string>& argumentos, const Generador& generar, std::ostream& salida);

}  // namespace taqui::oraculo
