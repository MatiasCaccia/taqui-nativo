#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace taqui::nucleo {

/// El texto se maneja por caracteres, como en Python: las posiciones de `source` se cuentan así.
std::u32string a_caracteres(std::string_view utf8);
std::string a_utf8(std::u32string_view texto);

/// Como `str.isspace` y `str.isalnum` de Python.
bool es_espacio(char32_t c);
bool es_alfanumerico(char32_t c);

/// Como `str.casefold` de Python: para comparar sin distinguir mayúsculas.
std::u32string sin_mayusculas(std::u32string_view texto);

/// Si el texto UTF-8 está vacío o solo tiene espacios.
bool en_blanco(std::string_view utf8);

struct Tramo {
    std::size_t desde, hasta;  ///< [desde, hasta), en caracteres del texto
};

/// Dónde está cada palabra dentro del texto de su segmento, en orden y sin dejar nada afuera; solo los espacios son
/// equivalentes. Nada si las palabras no reproducen el texto o si habría que partir una palabra.
std::optional<std::vector<Tramo>> alinear(std::u32string_view texto, const std::vector<std::u32string>& palabras);

}  // namespace taqui::nucleo
