#include "nucleo/turnos.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace taqui::nucleo {
namespace {

constexpr Ms hueco_maximo = 250;        // D3
constexpr Ms superposicion_minima = 200;  // D5
constexpr Ms segundo_hablante_pct = 30;  // D5: otro con este porcentaje o más vuelve ambigua la intervención
constexpr Ms propio_pct = 50;            // D5: el propio con menos de este porcentaje, también

}  // namespace

Turnos::Turnos(const nlohmann::json& segmentos) {
    // El contrato ya exige que vengan ordenados por inicio.
    for (const auto& segmento : segmentos) {
        const Intervalo turno{std::llrint(segmento.at("start").get<double>() * 1000),
                              std::llrint(segmento.at("end").get<double>() * 1000)};
        auto& unidos = por_voz_[segmento.at("speaker").get<std::string>()];
        if (!unidos.empty() && turno.ini <= unidos.back().fin)
            unidos.back().fin = std::max(unidos.back().fin, turno.fin);
        else
            unidos.push_back(turno);
    }
}

Ms Turnos::cobertura(const std::string& voz, Intervalo intervalo) const {
    Ms total = 0;
    for (const auto& turno : por_voz_.at(voz))
        total += std::max<Ms>(0, std::min(turno.fin, intervalo.fin) - std::max(turno.ini, intervalo.ini));
    return total;
}

std::vector<std::string> Turnos::detectados(Intervalo intervalo) const {
    std::vector<std::string> voces;
    for (const auto& [voz, turnos] : por_voz_)
        if (cobertura(voz, intervalo) > 0) voces.push_back(voz);
    return voces;
}

Turnos::Cercania Turnos::cercania(const std::string& voz, Intervalo intervalo) const {
    const auto& turnos = por_voz_.at(voz);  // nunca vacío: la voz existe porque tiene turnos
    Cercania mejor{-1, 0};
    for (const auto& turno : turnos) {
        const Ms distancia = std::max({Ms{0}, turno.ini - intervalo.fin, intervalo.ini - turno.fin});
        const Ms largo = turno.fin - turno.ini;
        if (mejor.distancia < 0 || distancia < mejor.distancia || (distancia == mejor.distancia && largo > mejor.largo))
            mejor = {distancia, largo};
    }
    return mejor;
}

std::string Turnos::desempatar(const std::vector<std::string>& candidatos, Intervalo intervalo,
                               const std::optional<std::string>& anterior) const {
    if (anterior && std::find(candidatos.begin(), candidatos.end(), *anterior) != candidatos.end()) return *anterior;
    // El turno más largo; los candidatos vienen por orden de etiqueta, así que a igual largo queda la menor.
    return *std::max_element(candidatos.begin(), candidatos.end(), [&](const auto& a, const auto& b) {
        return cercania(a, intervalo).largo < cercania(b, intervalo).largo;
    });
}

Asignacion Turnos::asignar(Intervalo intervalo, const std::optional<std::string>& anterior) const {
    std::vector<std::string> candidatos;
    Ms maxima = 0;
    for (const auto& [voz, turnos] : por_voz_) {
        const Ms cubierto = cobertura(voz, intervalo);
        if (cubierto > maxima) {
            maxima = cubierto;
            candidatos.clear();
        }
        if (cubierto == maxima && maxima > 0) candidatos.push_back(voz);
    }
    if (!candidatos.empty())
        return {desempatar(candidatos, intervalo, anterior),
                candidatos.size() > 1 ? Regla::empate : Regla::cobertura};

    Ms minima = hueco_maximo + 1;
    for (const auto& [voz, turnos] : por_voz_) {
        const Ms distancia = cercania(voz, intervalo).distancia;
        if (distancia < minima) {
            minima = distancia;
            candidatos.clear();
        }
        if (distancia == minima && minima <= hueco_maximo) candidatos.push_back(voz);
    }
    if (candidatos.empty()) return {std::nullopt, Regla::sin_turno};
    return {desempatar(candidatos, intervalo, anterior), Regla::cercania};
}

Ms Turnos::superpuesto(Intervalo intervalo) const {
    std::vector<std::pair<Ms, int>> cambios;
    for (const auto& [voz, turnos] : por_voz_) {
        for (const auto& turno : turnos) {
            if (turno.fin <= intervalo.ini || turno.ini >= intervalo.fin) continue;
            cambios.emplace_back(std::max(turno.ini, intervalo.ini), 1);
            cambios.emplace_back(std::min(turno.fin, intervalo.fin), -1);
        }
    }
    std::sort(cambios.begin(), cambios.end());  // en el mismo instante los fines van antes: un roce no cuenta
    Ms total = 0, previo = intervalo.ini;
    int activos = 0;
    for (const auto& [instante, cambio] : cambios) {
        if (activos >= 2) total += instante - previo;
        activos += cambio;
        previo = instante;
    }
    return total;
}

Marcas Turnos::marcas(Intervalo intervalo, const std::optional<std::string>& voz) const {
    const bool superpuesta = superpuesto(intervalo) >= superposicion_minima;
    if (!voz) return {superpuesta, true};
    const Ms duracion = intervalo.fin - intervalo.ini;
    Ms propia = 0, otra = 0;
    for (const auto& [otra_voz, turnos] : por_voz_) {
        const Ms cubierto = cobertura(otra_voz, intervalo);
        if (otra_voz == *voz)
            propia = cubierto;
        else
            otra = std::max(otra, cubierto);
    }
    // Porcentajes como productos de enteros, para que los valores límite no dependan del redondeo.
    return {superpuesta, propia * 100 < propio_pct * duracion || otra * 100 >= segundo_hablante_pct * duracion};
}

}  // namespace taqui::nucleo
