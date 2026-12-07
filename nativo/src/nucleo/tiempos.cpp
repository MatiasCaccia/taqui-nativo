#include "nucleo/tiempos.h"

#include <algorithm>
#include <charconv>
#include <string_view>

namespace taqui::nucleo {
namespace {

struct Decimal {
    Ms ms;       ///< los milisegundos enteros
    bool resto;  ///< si quedaba algo por debajo del milisegundo
};

/// Lee los dígitos de un número no negativo escrito sin exponente.
Decimal en_milesimas(std::string_view escrito) {
    Decimal d{0, false};
    int decimales = -1;  // -1 mientras no apareció el punto
    for (const char c : escrito) {
        if (c == '.') {
            decimales = 0;
        } else if (c >= '0' && c <= '9') {
            if (decimales >= 3) {
                d.resto = d.resto || c != '0';
                continue;
            }
            d.ms = d.ms * 10 + (c - '0');
            if (decimales >= 0) ++decimales;
        }
    }
    for (int k = std::max(decimales, 0); k < 3; ++k) d.ms *= 10;
    return d;
}

/// `round(s, 3)` de Python: redondea el valor binario exacto, con los empates al par.
Ms redondeado(double s) {
    char texto[400];
    const auto fin = std::to_chars(texto, texto + sizeof texto, s, std::chars_format::fixed, 3).ptr;
    return en_milesimas({texto, fin}).ms;
}

/// El número tal como Python lo escribe: los dígitos más cortos que lo identifican.
Decimal escrito(double s) {
    char texto[400];
    const auto fin = std::to_chars(texto, texto + sizeof texto, s, std::chars_format::fixed).ptr;
    return en_milesimas({texto, fin});
}

}  // namespace

std::optional<Intervalo> acotar(double inicio_s, double fin_s, double duracion_s) {
    const double fin = std::min(fin_s, segundos(escrito(duracion_s).ms));
    if (inicio_s >= fin) return std::nullopt;
    return cuantizar(inicio_s, fin);
}

Intervalo cuantizar(double inicio_s, double fin_s) {
    const Intervalo usual{redondeado(inicio_s), redondeado(fin_s)};
    if (usual.ini < usual.fin) return usual;
    // Los dos extremos caen en el mismo milisegundo: se toman los de la grilla que contienen el intervalo.
    const Decimal hasta = escrito(fin_s);
    return Intervalo{escrito(inicio_s).ms, hasta.ms + (hasta.resto ? 1 : 0)};
}

double redondear_a(double x, int decimales) {
    char texto[400];
    const auto fin = std::to_chars(texto, texto + sizeof texto, x, std::chars_format::fixed, decimales).ptr;
    double redondo = 0;
    std::from_chars(texto, fin, redondo);
    return redondo;
}

double segundos(Ms ms) { return static_cast<double>(ms) / 1000.0; }

Ms redondear_ms(double s) { return redondeado(s); }

Ms milisegundos_que_caben(double s) { return escrito(s).ms; }

bool a_lo_sumo_tres_decimales(double s) {
    char texto[400];
    const auto fin = std::to_chars(texto, texto + sizeof texto, s, std::chars_format::fixed, 3).ptr;
    double redondo = 0;
    std::from_chars(texto, fin, redondo);
    return redondo == s;
}

}  // namespace taqui::nucleo
