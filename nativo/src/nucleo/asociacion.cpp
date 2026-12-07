// La asociación de palabras y voces, como en src/asociacion/asociacion.py.
#include "nucleo/asociacion.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "nucleo/contrato.h"
#include "nucleo/segmentos.h"
#include "nucleo/texto.h"
#include "nucleo/tiempos.h"
#include "nucleo/turnos.h"

namespace taqui::nucleo {
namespace {

using nlohmann::json;

json voz_o_nada(const std::optional<std::string>& voz) { return voz ? json(*voz) : json(nullptr); }

json lista_de_voces(const std::vector<std::string>& voces) {
    json lista = json::array();
    for (const auto& voz : voces) lista.push_back({{"speaker", voz}, {"name", nullptr}});
    return lista;
}

/// Una fila de `transcription.json`. `superpuesta` es nulo cuando no hay intervalo con el que saberlo.
json intervencion(const Segmento& segmento, std::size_t indice, Tramo tramo, std::optional<Intervalo> intervalo,
                  const std::optional<std::string>& voz, json superpuesta, bool ambigua, const char* precision,
                  json detectados) {
    return {{"start", intervalo ? json(segundos(intervalo->ini)) : json(nullptr)},
            {"end", intervalo ? json(segundos(intervalo->fin)) : json(nullptr)},
            {"speaker", voz_o_nada(voz)},
            {"name", nullptr},
            {"text", a_utf8(std::u32string_view(segmento.texto).substr(tramo.desde, tramo.hasta - tramo.desde))},
            {"overlap", std::move(superpuesta)},
            {"ambiguous", ambigua},
            {"timing", precision},
            {"speakers_detected", std::move(detectados)},
            {"source", {{"segment", indice}, {"start", tramo.desde}, {"end", tramo.hasta}}}};
}

/// Cómo se decidió, como lo cuenta la app en Python en `transcription.meta.json`.
struct Conteos {
    int palabras = 0, palabras_por_empate = 0, palabras_por_hueco = 0, palabras_sin_hablante = 0;
    int segmentos_respaldo = 0, segmentos_sin_tiempo = 0;
};

/// Una intervención por cada racha de palabras del mismo hablante (D4). Vacía si las palabras no sirven: no
/// reproducen el texto, o cortarlas invertiría el orden. `anterior` es el hablante de la palabra anterior en todo
/// `asr.json`; solo avanza si las palabras se usan.
std::vector<json> por_palabras(const Segmento& segmento, std::size_t indice, const Turnos& turnos,
                               std::optional<std::string>& anterior, Conteos& conteos) {
    const auto tramos = alinear(segmento);
    if (!tramos) return {};

    std::vector<std::optional<std::string>> voces;
    std::vector<bool> dudosas;
    std::optional<std::string> previa = anterior;
    Conteos contadas = conteos;  // solo valen si las palabras se usan
    for (const auto& palabra : segmento.palabras) {
        const auto asignada = turnos.asignar(palabra.intervalo, previa);
        previa = asignada.voz;
        voces.push_back(asignada.voz);
        // La duda de una palabra, por cómo se la asignó o por sus marcas, pasa a su intervención.
        const bool desempatada = asignada.regla == Regla::empate || asignada.regla == Regla::cercania;
        dudosas.push_back(desempatada || turnos.marcas(palabra.intervalo, asignada.voz).ambigua);
        ++contadas.palabras;
        contadas.palabras_por_empate += asignada.regla == Regla::empate;
        contadas.palabras_por_hueco += asignada.regla == Regla::cercania;
        contadas.palabras_sin_hablante += !asignada.voz;
    }

    std::vector<json> salida;
    Ms inicio_previo = 0;
    for (std::size_t desde = 0, hasta = 0; desde < voces.size(); desde = hasta) {
        Intervalo total = segmento.palabras[desde].intervalo;
        bool dudosa = false;
        for (hasta = desde; hasta < voces.size() && voces[hasta] == voces[desde]; ++hasta) {
            total.ini = std::min(total.ini, segmento.palabras[hasta].intervalo.ini);
            total.fin = std::max(total.fin, segmento.palabras[hasta].intervalo.fin);
            dudosa = dudosa || dudosas[hasta];
        }
        if (total.ini < inicio_previo) return {};
        inicio_previo = total.ini;
        const auto marcas = turnos.marcas(total, voces[desde]);
        salida.push_back(intervencion(segmento, indice, {(*tramos)[desde].desde, (*tramos)[hasta - 1].hasta}, total,
                                      voces[desde], marcas.superpuesta, marcas.ambigua || dudosa, "word",
                                      lista_de_voces(turnos.detectados(total))));
    }
    anterior = previa;
    conteos = contadas;
    return salida;
}

/// El segmento entero, sin reconstruir nada. Solo tiene hablante si uno solo lo cubre completo, y ese pasa a ser el
/// anterior.
json respaldo(const Segmento& segmento, std::size_t indice, const Turnos& turnos,
              std::optional<std::string>& anterior) {
    Tramo tramo{0, segmento.texto.size()};
    while (tramo.desde < tramo.hasta && es_espacio(segmento.texto[tramo.desde])) ++tramo.desde;
    while (tramo.hasta > tramo.desde && es_espacio(segmento.texto[tramo.hasta - 1])) --tramo.hasta;

    const auto intervalo = intervalo_confiable(segmento);
    anterior = std::nullopt;
    if (!intervalo)
        return intervencion(segmento, indice, tramo, std::nullopt, std::nullopt, nullptr, true, "unknown", nullptr);
    const auto detectados = turnos.detectados(*intervalo);
    std::optional<std::string> voz;
    if (detectados.size() == 1 && !segmento.palabras_fuera_del_audio &&
        turnos.cobertura(detectados.front(), *intervalo) == intervalo->fin - intervalo->ini)
        voz = detectados.front();
    anterior = voz;
    const auto marcas = turnos.marcas(*intervalo, voz);
    return intervencion(segmento, indice, tramo, intervalo, voz, marcas.superpuesta, marcas.ambigua, "segment",
                        lista_de_voces(detectados));
}

/// Los conteos de las intervenciones ya armadas, junto a los del recorrido.
json resumir(const Conteos& conteos, const json& intervenciones) {
    int sin_hablante = 0, sin_tiempo = 0, superpuestas = 0, ambiguas = 0;
    for (const auto& fila : intervenciones) {
        sin_hablante += fila["speaker"].is_null();
        sin_tiempo += fila["timing"] == "unknown";
        superpuestas += fila["overlap"] == true;
        ambiguas += fila["ambiguous"] == true;
    }
    return {{"palabras", conteos.palabras},
            {"palabras_por_empate", conteos.palabras_por_empate},
            {"palabras_por_hueco", conteos.palabras_por_hueco},
            {"palabras_sin_hablante", conteos.palabras_sin_hablante},
            {"segmentos_respaldo", conteos.segmentos_respaldo},
            {"segmentos_sin_tiempo", conteos.segmentos_sin_tiempo},
            {"intervenciones", intervenciones.size()},
            {"intervenciones_sin_hablante", sin_hablante},
            {"intervenciones_sin_tiempo", sin_tiempo},
            {"intervenciones_overlap", superpuestas},
            {"intervenciones_ambiguous", ambiguas}};
}

void exigir(const char* paso, const char* archivo, std::vector<std::string> violaciones) {
    if (violaciones.empty()) return;
    const std::string mensaje = std::string(archivo) + " no cumple el contrato (" + std::to_string(violaciones.size()) +
                                " violaciones; primera: " + violaciones.front() + ")";
    throw ErrorAsociacion(paso, mensaje, std::move(violaciones));
}

}  // namespace

Asociacion asociar(const json& asr, const json& diarizacion, double duracion_s) {
    exigir("diarizacion", "diarization.json", violaciones_diarizacion(diarizacion, duracion_s));
    exigir("asr", "asr.json", violaciones_asr(asr, duracion_s));
    if (asr["segments"].empty())
        throw ErrorAsociacion("asr", "asr.json: sin habla transcrita, no hay ningún segmento con texto");

    const Turnos turnos(diarizacion["segments"]);
    json intervenciones = json::array();
    std::optional<std::string> anterior;
    Recortes recortes;
    Conteos conteos;
    for (std::size_t i = 0; i < asr["segments"].size(); ++i) {
        const Segmento segmento = normalizar(asr["segments"][i], duracion_s, &recortes);
        auto partes = por_palabras(segmento, i, turnos, anterior, conteos);
        if (partes.empty()) {
            partes.push_back(respaldo(segmento, i, turnos, anterior));
            ++conteos.segmentos_respaldo;
            conteos.segmentos_sin_tiempo += partes.back()["timing"] == "unknown";
        }
        for (auto& parte : partes) intervenciones.push_back(std::move(parte));
    }
    json resumen = resumir(conteos, intervenciones);
    return {{{"segments", std::move(intervenciones)}},
            {{"segmentos_recortados", recortes.segmentos_recortados},
             {"intervalos_segmento_descartados", recortes.intervalos_segmento_descartados},
             {"palabras_recortadas", recortes.palabras_recortadas},
             {"palabras_descartadas", recortes.palabras_descartadas}},
            std::move(resumen)};
}

}  // namespace taqui::nucleo
