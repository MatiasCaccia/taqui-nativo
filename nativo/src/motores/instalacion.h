// Dónde están los programas y modelos que no vienen con taqui, y cómo se comprueba que sean los esperados.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "motores/errores.h"

namespace taqui::motores {

/// Un archivo que tiene que estar, con ruta relativa a la carpeta de su motor.
struct Fijado {
    std::string ruta, sha256;
};

/// El valor de una variable de entorno, o vacío.
std::string variable(const char* nombre);

/// La carpeta de motores: `TAQUI_MOTORES` si está puesta; si no, la de datos del usuario.
std::filesystem::path motores_por_defecto();

/// Comprueba que en `motores`/`carpeta` esté cada archivo fijado, con su SHA-256, y devuelve esa carpeta. `nombre` y
/// `seccion` (del README) son para el mensaje.
std::filesystem::path carpeta_verificada(const std::filesystem::path& motores, const std::string& carpeta,
                                         const std::vector<Fijado>& esperados, const std::string& nombre,
                                         const std::string& seccion);

}  // namespace taqui::motores
