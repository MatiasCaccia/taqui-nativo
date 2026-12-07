#pragma once

// Las comprobaciones que comparten los contratos. Uso interno del núcleo.

#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::nucleo::reglas {

/// El campo, si es un número finito. `true` y `false` no cuentan como números.
std::optional<double> numero(const nlohmann::json& objeto, const char* clave);

bool texto_con_contenido(const nlohmann::json& objeto, const char* clave);

/// El valor como se lo muestra dentro de una violación.
std::string escrito(const nlohmann::json& valor);
std::string escrito(double valor);

void campos_no_permitidos(const nlohmann::json& objeto, std::initializer_list<std::string_view> permitidos,
                          const std::string& lugar, std::vector<std::string>& violaciones);

}  // namespace taqui::nucleo::reglas
