// Lo que en la app en Python hace src/diarizacion/segmentos.py.
#include "nucleo/diarizacion.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "nucleo/tiempos.h"

namespace taqui::nucleo {
namespace {

struct Escrito {
    Ms ini, fin;
    std::string voz;
};

}  // namespace

Normalizada normalizar_turnos(const std::vector<TurnoCrudo>& turnos, double duracion_s) {
    const Ms tope = milisegundos_que_caben(duracion_s);
    Normalizada n;
    std::vector<Escrito> escritos;
    double exceso = 0.0;
    for (const auto& turno : turnos) {
        if (!std::isfinite(turno.inicio_s) || !std::isfinite(turno.fin_s) || turno.inicio_s >= duracion_s ||
            turno.fin_s <= 0) {
            ++n.descartados;
            continue;
        }
        const Ms ini = turno.inicio_s <= 0 ? 0 : std::min(redondear_ms(turno.inicio_s), tope);
        const Ms fin = std::min(redondear_ms(turno.fin_s), tope);
        if (ini >= fin) {
            ++n.descartados;
            continue;
        }
        if (turno.fin_s > duracion_s || turno.inicio_s < 0) {
            ++n.corregidos;
            exceso = std::max(exceso, turno.fin_s - duracion_s);
        }
        escritos.push_back({ini, fin, turno.voz});
    }
    std::sort(escritos.begin(), escritos.end(), [](const Escrito& a, const Escrito& b) {
        return std::tie(a.ini, a.fin, a.voz) < std::tie(b.ini, b.fin, b.voz);
    });
    auto segmentos = nlohmann::ordered_json::array();
    for (const auto& e : escritos)
        segmentos.push_back({{"start", segundos(e.ini)}, {"end", segundos(e.fin)}, {"speaker", e.voz}});
    n.diarizacion = {{"segments", std::move(segmentos)}};
    n.exceso_fin_max_s = redondear_a(exceso, 4);
    return n;
}

}  // namespace taqui::nucleo
