// Los nombres de las voces, como en src/asociacion/etiquetado.py.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::nucleo {

using Nombres = std::map<std::string, std::optional<std::string>>;  ///< por etiqueta

/// Sin espacios en los extremos y con uno solo entre palabras. Nada si queda vacío.
std::optional<std::string> normalizar_nombre(std::string_view escrito);

/// El nombre de cada etiqueta de `orden`. Los que coinciden sin distinguir mayúsculas son la misma persona y llevan
/// la primera forma, en ese orden. Una etiqueta sin nombre escrito queda sin nombre.
Nombres unificar_nombres(const std::vector<std::string>& orden, const std::map<std::string, std::string>& escritos);

/// Los nombres escritos en las otras voces que empiezan como lo escrito en `etiqueta`, sin distinguir mayúsculas,
/// sin repetir y en el orden de `orden`.
std::vector<std::string> sugerencias(const std::vector<std::string>& orden,
                                     const std::map<std::string, std::string>& escritos, const std::string& etiqueta);

/// Completa los campos `name` de una `transcription.json`. No toca nada más.
void poner_nombres(nlohmann::json& transcripcion, const Nombres& nombres);

}  // namespace taqui::nucleo
