// La lectura de los segmentos de asr.json, que comparten la asociación y el contrato de salida.
#include "nucleo/segmentos.h"

namespace taqui::nucleo {

namespace {

/// El intervalo recortado al audio. Cuenta como descartado si no queda nada, y como recortado si se pasaba.
std::optional<Intervalo> leer_intervalo(const nlohmann::json& item, double duracion_s, int& recortados,
                                        int& descartados) {
    const double fin = item.at("end").get<double>();
    const auto intervalo = acotar(item.at("start").get<double>(), fin, duracion_s);
    if (!intervalo)
        ++descartados;
    else if (fin > duracion_s)
        ++recortados;
    return intervalo;
}

}  // namespace

Segmento normalizar(const nlohmann::json& crudo, double duracion_s, Recortes* recortes) {
    Recortes sin_uso;
    Recortes& cuenta = recortes ? *recortes : sin_uso;
    Segmento segmento;
    segmento.texto = a_caracteres(crudo.at("text").get_ref<const std::string&>());
    for (const auto& palabra : crudo.at("words")) {
        const auto intervalo =
            leer_intervalo(palabra, duracion_s, cuenta.palabras_recortadas, cuenta.palabras_descartadas);
        if (intervalo)
            segmento.palabras.push_back({*intervalo, a_caracteres(palabra.at("word").get_ref<const std::string&>())});
        else
            segmento.palabras_fuera_del_audio = true;  // lo que se pierde ya no respalda la atribución
    }
    if (!crudo.at("start").is_null())
        segmento.intervalo = leer_intervalo(crudo, duracion_s, cuenta.segmentos_recortados,
                                            cuenta.intervalos_segmento_descartados);
    return segmento;
}

std::optional<std::vector<Tramo>> alinear(const Segmento& segmento) {
    if (segmento.palabras_fuera_del_audio) return std::nullopt;
    std::vector<std::u32string> textos;
    for (const auto& palabra : segmento.palabras) textos.push_back(palabra.texto);
    return alinear(segmento.texto, textos);
}

std::optional<Intervalo> intervalo_confiable(const Segmento& segmento) {
    if (!segmento.intervalo) return std::nullopt;
    for (const auto& palabra : segmento.palabras)
        if (palabra.intervalo.ini < segmento.intervalo->ini || palabra.intervalo.fin > segmento.intervalo->fin)
            return std::nullopt;
    return segmento.intervalo;
}

}  // namespace taqui::nucleo
