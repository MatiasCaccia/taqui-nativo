#pragma once

#include <cstdint>
#include <optional>

namespace taqui::nucleo {

/// Los tiempos se comparan en milisegundos enteros, para que los límites no dependan de la coma flotante.
using Ms = std::int64_t;

struct Intervalo {
    Ms ini, fin;
};

/// El intervalo de un segmento o una palabra de `asr.json`, redondeado a milisegundos como lo hace Python y recortado
/// a la duración del audio. Nada si no queda un intervalo representable.
std::optional<Intervalo> acotar(double inicio_s, double fin_s, double duracion_s);

double segundos(Ms ms);

/// Un intervalo finito `0 <= inicio < fin` en milisegundos, como `cuantizar_intervalo` de src/tiempos.py: el redondeo
/// usual y, si los dos extremos caen en el mismo, los de la grilla que lo contienen.
Intervalo cuantizar(double inicio_s, double fin_s);

/// `round(x, decimales)` de Python.
double redondear_a(double x, int decimales);

/// `round(s, 3)` de Python, en milisegundos, para un número no negativo.
Ms redondear_ms(double s);

/// Los milisegundos enteros que caben en una duración no negativa, leída como Python la escribe.
Ms milisegundos_que_caben(double s);

/// Si redondear a tres decimales, como `round(s, 3)` de Python, deja el número igual.
bool a_lo_sumo_tres_decimales(double s);

}  // namespace taqui::nucleo
