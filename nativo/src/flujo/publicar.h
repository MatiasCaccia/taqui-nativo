#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "flujo/errores.h"

namespace taqui::flujo {

/// Publica en `carpeta` los `archivos` (nombre y contenido) y borra los de `borrar`, como una unidad: todo o, si algo
/// falla, lo anterior byte a byte. Como `escribir_juntos` de src/asociacion/salida.py.
void escribir_juntos(const std::filesystem::path& carpeta,
                     const std::vector<std::pair<std::string, std::string>>& archivos,
                     const std::vector<std::string>& borrar = {});

}  // namespace taqui::flujo
