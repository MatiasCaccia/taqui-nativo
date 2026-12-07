#include "nucleo/fragmentos.h"

#include <algorithm>
#include <set>
#include <tuple>

#include "nucleo/segmentos.h"
#include "nucleo/texto.h"

namespace taqui::nucleo {
namespace {

using nlohmann::json;

constexpr Ms minimo = 5'000;
constexpr Ms maximo = 15'000;

Ms largo(const Intervalo& i) { return i.fin - i.ini; }

/// Del más largo al más corto; a igual largo, el que empieza antes.
bool antes(const Intervalo& a, const Intervalo& b) {
    return largo(a) != largo(b) ? largo(a) > largo(b) : a.ini < b.ini;
}

/// Los 15 s centrales si dura más.
Intervalo recortar(Intervalo i) {
    const Ms sobra = largo(i) - maximo;
    if (sobra <= 0) return i;
    return {i.ini + sobra / 2, i.ini + sobra / 2 + maximo};
}

std::u32string_view sin_bordes(std::u32string_view texto) {
    while (!texto.empty() && es_espacio(texto.front())) texto.remove_prefix(1);
    while (!texto.empty() && es_espacio(texto.back())) texto.remove_suffix(1);
    return texto;
}

/// Las palabras cuyo punto medio cae en el intervalo; un segmento sin palabras utilizables entra solo si cabe entero.
void poner_texto(const std::vector<Segmento>& segmentos, Fragmento& fragmento) {
    const Intervalo& f = fragmento.intervalo;
    std::u32string elegido;
    const auto elegir = [&](std::u32string_view parte) {
        if (!elegido.empty()) elegido += U' ';
        elegido += parte;
    };
    for (const auto& segmento : segmentos) {
        const auto tramos = alinear(segmento);
        const std::u32string_view texto = segmento.texto;
        if (!tramos || tramos->empty()) {
            if (const auto intervalo = intervalo_confiable(segmento)) {
                if (intervalo->ini < f.fin && intervalo->fin > f.ini) {
                    fragmento.texto_incierto = true;
                    if (f.ini <= intervalo->ini && intervalo->fin <= f.fin) elegir(sin_bordes(texto));
                }
            } else if (std::any_of(segmento.palabras.begin(), segmento.palabras.end(), [&](const Palabra& p) {
                           return p.intervalo.ini < f.fin && p.intervalo.fin > f.ini;
                       })) {
                fragmento.texto_incierto = true;
            }
            continue;
        }
        std::optional<Tramo> grupo;
        for (std::size_t i = 0; i < tramos->size(); ++i) {
            const Intervalo& palabra = segmento.palabras[i].intervalo;
            const Ms medio_doble = palabra.ini + palabra.fin;
            if (2 * f.ini <= medio_doble && medio_doble < 2 * f.fin) {
                if (grupo)
                    grupo->hasta = (*tramos)[i].hasta;
                else
                    grupo = (*tramos)[i];
            } else if (grupo) {
                elegir(texto.substr(grupo->desde, grupo->hasta - grupo->desde));
                grupo.reset();
            }
        }
        if (grupo) elegir(texto.substr(grupo->desde, grupo->hasta - grupo->desde));
    }
    fragmento.texto = a_utf8(elegido);
}

}  // namespace

std::map<std::string, std::vector<Intervalo>> tramos_solos(const Turnos& turnos) {
    std::vector<std::tuple<Ms, int, std::string>> eventos;
    std::map<std::string, std::vector<Intervalo>> solos;
    for (const auto& [voz, suyos] : turnos.por_voz()) {
        solos[voz];
        for (const auto& turno : suyos) {
            eventos.emplace_back(turno.ini, 1, voz);
            eventos.emplace_back(turno.fin, -1, voz);
        }
    }
    std::sort(eventos.begin(), eventos.end());  // en el mismo instante, los fines (−1) van antes que los inicios
    std::set<std::string> activas;
    Ms previo = 0;
    for (const auto& [t, cambio, voz] : eventos) {
        if (t > previo && activas.size() == 1) {
            auto& tramos = solos[*activas.begin()];
            if (!tramos.empty() && tramos.back().fin == previo)
                tramos.back().fin = t;
            else
                tramos.push_back({previo, t});
        }
        if (cambio > 0)
            activas.insert(voz);
        else
            activas.erase(voz);
        previo = t;
    }
    return solos;
}

std::vector<Voz> voces(const json& asr, const json& diarizacion, double duracion_s) {
    const Turnos turnos(diarizacion.at("segments"));
    std::vector<Segmento> segmentos;
    for (const auto& crudo : asr.at("segments")) segmentos.push_back(normalizar(crudo, duracion_s));

    std::vector<Voz> salida;
    for (auto& [etiqueta, solos] : tramos_solos(turnos)) {
        const auto& suyos = turnos.por_voz().at(etiqueta);
        Voz voz{etiqueta, 0, Origen::candidatos, {}};
        for (const auto& turno : suyos) voz.tiempo_habla += largo(turno);

        Ms total = 0;
        for (const auto& tramo : solos) total += largo(tramo);
        std::vector<Intervalo> elegidos;
        for (const auto& tramo : solos)
            if (largo(tramo) >= minimo && largo(tramo) * static_cast<Ms>(solos.size()) >= total) elegidos.push_back(tramo);
        std::sort(elegidos.begin(), elegidos.end(), antes);
        if (elegidos.empty()) {
            voz.origen = solos.empty() ? Origen::turno_mas_largo : Origen::tramo_solo_mas_largo;
            const auto& de_donde = solos.empty() ? suyos : solos;
            elegidos.push_back(*std::min_element(de_donde.begin(), de_donde.end(), antes));
        }
        for (const auto& intervalo : elegidos) {
            Fragmento fragmento{recortar(intervalo), {}, voz.origen == Origen::turno_mas_largo, false};
            poner_texto(segmentos, fragmento);
            voz.fragmentos.push_back(std::move(fragmento));
        }
        salida.push_back(std::move(voz));
    }
    std::stable_sort(salida.begin(), salida.end(),
                     [](const Voz& a, const Voz& b) { return a.tiempo_habla > b.tiempo_habla; });
    return salida;
}

}  // namespace taqui::nucleo
