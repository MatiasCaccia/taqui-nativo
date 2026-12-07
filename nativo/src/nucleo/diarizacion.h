#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::nucleo {

/// Un turno tal como lo entrega el motor, sin acotar al audio.
struct TurnoCrudo {
    double inicio_s, fin_s;
    std::string voz;
};

struct Normalizada {
    nlohmann::ordered_json diarizacion;  ///< `diarization.json`, con los segmentos por inicio, fin y voz
    std::size_t corregidos = 0;
    std::size_t descartados = 0;
    double exceso_fin_max_s = 0.0;  ///< lo más que se pasaba del audio un segmento que igual se escribe
};

/// Como src/diarizacion/segmentos.py: recortar y no descartar. Solo se tira lo que no tiene ninguna parte dentro del
/// audio o queda vacío al redondear a milisegundos.
Normalizada normalizar_turnos(const std::vector<TurnoCrudo>& turnos, double duracion_s);

}  // namespace taqui::nucleo
