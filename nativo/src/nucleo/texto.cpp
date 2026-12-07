#include "nucleo/texto.h"

#include <algorithm>
#include <iterator>

namespace taqui::nucleo {
namespace {

struct Rango {
    char32_t desde, hasta;
};

constexpr Rango alfanumericos[] = {
#include "nucleo/tabla_alfanumericos.inc"
};

struct Plegado {
    char32_t c;
    char32_t en[3];  // los ceros del final no cuentan
};

constexpr Plegado plegados[] = {
#include "nucleo/tabla_casefold.inc"
};

/// Lee el carácter que empieza en `i` y avanza. El texto viene de un JSON ya leído, así que es UTF-8 válido.
char32_t siguiente(std::string_view utf8, std::size_t& i) {
    const auto primero = static_cast<unsigned char>(utf8[i++]);
    if (primero < 0x80) return primero;
    const int continuaciones = primero >= 0xF0 ? 3 : primero >= 0xE0 ? 2 : 1;
    auto c = static_cast<char32_t>(primero & (0x3F >> continuaciones));
    for (int k = 0; k < continuaciones && i < utf8.size(); ++k)
        c = (c << 6) | static_cast<char32_t>(static_cast<unsigned char>(utf8[i++]) & 0x3F);
    return c;
}

std::vector<std::u32string_view> partir_por_espacios(std::u32string_view texto) {
    std::vector<std::u32string_view> partes;
    for (std::size_t i = 0; i < texto.size();) {
        if (es_espacio(texto[i])) {
            ++i;
            continue;
        }
        std::size_t fin = i;
        while (fin < texto.size() && !es_espacio(texto[fin])) ++fin;
        partes.push_back(texto.substr(i, fin - i));
        i = fin;
    }
    return partes;
}

std::size_t saltar_espacios(std::u32string_view texto, std::size_t i) {
    while (i < texto.size() && es_espacio(texto[i])) ++i;
    return i;
}

/// Dónde termina `palabra` si empieza en `i`. Entre sus partes admite cualquier cantidad de espacios.
std::optional<std::size_t> calzar(std::u32string_view texto, std::size_t i, std::u32string_view palabra) {
    const auto partes = partir_por_espacios(palabra);
    if (partes.empty()) return std::nullopt;
    for (std::size_t k = 0; k < partes.size(); ++k) {
        if (k > 0) {
            if (i >= texto.size() || !es_espacio(texto[i])) return std::nullopt;
            i = saltar_espacios(texto, i);
        }
        if (texto.substr(i, partes[k].size()) != partes[k]) return std::nullopt;
        i += partes[k].size();
    }
    return i;
}

}  // namespace

std::u32string sin_mayusculas(std::u32string_view texto) {
    std::u32string salida;
    for (const char32_t c : texto) {
        const auto it = std::lower_bound(std::begin(plegados), std::end(plegados), c,
                                         [](const Plegado& p, char32_t buscado) { return p.c < buscado; });
        if (it == std::end(plegados) || it->c != c) {
            salida += c;
            continue;
        }
        for (const char32_t parte : it->en)
            if (parte != 0) salida += parte;
    }
    return salida;
}

std::u32string a_caracteres(std::string_view utf8) {
    std::u32string texto;
    for (std::size_t i = 0; i < utf8.size();) texto += siguiente(utf8, i);
    return texto;
}

std::string a_utf8(std::u32string_view texto) {
    std::string utf8;
    for (const char32_t c : texto) {
        const int bytes = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (bytes == 1) {
            utf8 += static_cast<char>(c);
            continue;
        }
        utf8 += static_cast<char>(((0xF00 >> bytes) & 0xFF) | (c >> (6 * (bytes - 1))));
        for (int k = bytes - 2; k >= 0; --k) utf8 += static_cast<char>(0x80 | ((c >> (6 * k)) & 0x3F));
    }
    return utf8;
}

bool es_espacio(char32_t c) {  // los 29 caracteres de `str.isspace`
    return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

bool es_alfanumerico(char32_t c) {
    const auto* despues = std::upper_bound(std::begin(alfanumericos), std::end(alfanumericos), c,
                                           [](char32_t valor, const Rango& r) { return valor < r.desde; });
    return despues != std::begin(alfanumericos) && c <= std::prev(despues)->hasta;
}

bool en_blanco(std::string_view utf8) {
    for (std::size_t i = 0; i < utf8.size();)
        if (!es_espacio(siguiente(utf8, i))) return false;
    return true;
}

std::optional<std::vector<Tramo>> alinear(std::u32string_view texto, const std::vector<std::u32string>& palabras) {
    std::vector<Tramo> tramos;
    std::size_t cursor = 0;
    for (const auto& palabra : palabras) {
        cursor = saltar_espacios(texto, cursor);
        const auto fin = calzar(texto, cursor, palabra);
        if (!fin) return std::nullopt;
        if (*fin < texto.size() && es_alfanumerico(texto[*fin - 1]) && es_alfanumerico(texto[*fin]))
            return std::nullopt;
        tramos.push_back({cursor, *fin});
        cursor = *fin;
    }
    if (tramos.empty() || saltar_espacios(texto, cursor) != texto.size()) return std::nullopt;
    return tramos;
}

}  // namespace taqui::nucleo
