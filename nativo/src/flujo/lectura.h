#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::flujo {

/// La transcripción no se puede leer.
struct ErrorLectura : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Un turno como se muestra: vecinos inequívocos del mismo hablante, juntos.
struct Fila {
    std::string hablante;  ///< el nombre con su etiqueta, la etiqueta sola o «Hablante no identificado»
    std::string voz;       ///< la etiqueta, vacía si no hay
    std::string detalle;   ///< los tiempos y las advertencias
    std::string texto;
};

struct Lectura {
    std::vector<std::string> avisos;
    std::vector<Fila> filas;
};

/// La vista de lectura de una `transcription.json`, igual a la de la app en Python (src/interfaz/presentacion.py).
Lectura leer(const nlohmann::json& transcripcion);

/// La de la reunión que está en `carpeta`. Solo lee.
Lectura leer_reunion(const std::filesystem::path& carpeta);

/// Lo que se copia: la lectura en Markdown, con el texto transcripto sin interpretar.
std::string a_markdown(const Lectura& lectura);

/// Lo mismo con formato, para pegar en un correo o un documento.
std::string a_html(const Lectura& lectura);

/// Un archivo JSON entero. Lanza `ErrorLectura` si no se puede abrir o no es JSON.
nlohmann::json leer_json(const std::filesystem::path& ruta);

}  // namespace taqui::flujo
