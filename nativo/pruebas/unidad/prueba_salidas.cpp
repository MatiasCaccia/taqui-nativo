// Contratos de `transcription.json` y `speakers.json`. Los casos salen de tests/asociacion/ de la app en Python.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <functional>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "nucleo/contrato.h"

using nlohmann::json;
using Catch::Matchers::ContainsSubstring;
using taqui::nucleo::violaciones_completado;
using taqui::nucleo::violaciones_speakers;
using taqui::nucleo::violaciones_transcripcion;

namespace {

using Etiquetas = std::set<std::string>;

/// Una fila del formato anterior, sin trazabilidad.
const json historica = json::parse(R"({"start":1.0,"end":2.0,"speaker":"A","name":null,"text":"hola",
                                       "overlap":false,"ambiguous":false})");

/// `asr.json` de un segmento y la fila del formato actual que le corresponde.
const json asr = json::parse(R"({"language":"es","segments":[{"start":0.0,"end":2.0,"text":"No firmo.",
    "words":[{"word":"No","start":0.0,"end":0.4},{"word":"firmo.","start":0.4,"end":1.0}]}]})");
const json actual = json::parse(R"({"start":0.0,"end":1.0,"speaker":"A","name":null,"text":"No firmo.",
    "overlap":false,"ambiguous":false,"timing":"word","speakers_detected":[{"speaker":"A","name":null}],
    "source":{"segment":0,"start":0,"end":9}})");
const json sin_tiempo = json::parse(R"({"start":null,"end":null,"speaker":null,"name":null,"text":"No firmo.",
    "overlap":null,"ambiguous":true,"timing":"unknown","speakers_detected":null,
    "source":{"segment":0,"start":0,"end":9}})");

json transcripcion(std::vector<json> filas) { return {{"segments", std::move(filas)}}; }

json cambiada(json fila, const json& cambios) {
    for (const auto& cambio : cambios.items()) fila[cambio.key()] = cambio.value();
    return fila;
}

/// La fila actual recortada a un tramo de su texto, con su intervalo.
json parte(double ini, double fin, const char* texto, int desde, int hasta) {
    return cambiada(actual, {{"start", ini}, {"end", fin}, {"text", texto},
                             {"source", {{"segment", 0}, {"start", desde}, {"end", hasta}}}});
}

std::string juntas(const std::vector<std::string>& violaciones) {
    std::string todas;
    for (const auto& v : violaciones) todas += v + "\n";
    return todas;
}

std::string revisar(const json& datos, const json* original = nullptr, double duracion = 5.0,
                    const Etiquetas& etiquetas = {"A", "B"}) {
    return juntas(violaciones_transcripcion(datos, duracion, etiquetas, original));
}

struct Caso {
    json fila;
    const char* regla;
};

}  // namespace

// ---------- transcription.json, formato anterior ----------

TEST_CASE("acepta una transcripción del formato anterior") {
    CHECK(revisar(transcripcion({historica})) == "");
    CHECK(revisar(transcripcion({cambiada(historica, {{"speaker", nullptr}})})) == "");
    CHECK(revisar(transcripcion({cambiada(historica, {{"name", "Lidia"}})})) == "");
    CHECK(revisar(transcripcion({})) == "");
}

TEST_CASE("rechaza una fila del formato anterior y dice cuál y por qué") {
    const auto caso = GENERATE(values<Caso>({
        {cambiada(historica, {{"extra", 1}}), "campo no permitido 'extra'"},
        {cambiada(historica, {{"speaker", "SPEAKER_09"}}), "'speaker'"},
        {cambiada(historica, {{"speaker", 3}}), "'speaker'"},
        {cambiada(historica, {{"name", ""}}), "'name'"},
        {cambiada(historica, {{"text", " hola"}}), "'text'"},
        {cambiada(historica, {{"text", ""}}), "'text'"},
        {cambiada(historica, {{"overlap", 0}}), "'overlap' no es booleano"},
        {cambiada(historica, {{"ambiguous", nullptr}}), "'ambiguous' no es booleano"},
        {cambiada(historica, {{"end", 11.0}}), "supera la duración"},
        {cambiada(historica, {{"end", 1.0}}), "0 <= start < end"},
        {cambiada(historica, {{"start", -1.0}}), "0 <= start < end"},
        {cambiada(historica, {{"start", true}}), "'start' no es un número finito"},
        {cambiada(historica, {{"start", 1.2345}}), "más de 3 decimales"},
        {cambiada(historica, {{"start", 0.1 + 0.2}}), "más de 3 decimales"},
        {json(7), "no es un objeto"},
    }));
    CAPTURE(caso.fila);

    CHECK_THAT(revisar(transcripcion({caso.fila})), ContainsSubstring("segments[0]: ") && ContainsSubstring(caso.regla));
}

TEST_CASE("pide todos los campos") {
    json fila = historica;
    fila.erase("overlap");
    fila.erase("name");

    CHECK_THAT(revisar(transcripcion({fila})),
               ContainsSubstring("falta el campo 'overlap'") && ContainsSubstring("falta el campo 'name'"));
}

TEST_CASE("rechaza una raíz que no es la de una transcripción") {
    CHECK_THAT(revisar(json::array()), ContainsSubstring("no es un objeto JSON"));
    CHECK_THAT(revisar(json::object()), ContainsSubstring("'segments' falta o no es una lista"));
    CHECK_THAT(revisar({{"segments", 3}}), ContainsSubstring("'segments' falta o no es una lista"));
    CHECK_THAT(revisar({{"segments", json::array()}, {"x", 1}}), ContainsSubstring("campo no permitido 'x'"));
}

TEST_CASE("el formato anterior va ordenado por inicio") {
    const json antes = cambiada(historica, {{"start", 0.5}});

    CHECK(revisar(transcripcion({antes, historica})) == "");
    CHECK_THAT(revisar(transcripcion({historica, antes})), ContainsSubstring("segments[1]: rompe el orden por start"));
}

TEST_CASE("sin duración conocida no hay fin que se pase") {
    const auto infinita = std::numeric_limits<double>::infinity();

    CHECK(revisar(transcripcion({cambiada(historica, {{"end", 99999.0}})}), nullptr, infinita) == "");
}

// ---------- transcription.json, formato actual ----------

TEST_CASE("acepta una transcripción del formato actual") {
    CHECK(revisar(transcripcion({actual})) == "");
    CHECK(revisar(transcripcion({sin_tiempo})) == "");
    CHECK(revisar(transcripcion({cambiada(
              actual, {{"name", "Lucía"}, {"speakers_detected", {{{"speaker", "A"}, {"name", "Lucía"}}}}})})) == "");
    CHECK(revisar(transcripcion({cambiada(actual, {{"speaker", nullptr}, {"ambiguous", true},
                                                   {"speakers_detected", json::array()}})})) == "");
}

TEST_CASE("el formato actual no exige orden por inicio") {
    const json primera = parte(1.0, 1.5, "No", 0, 2);
    const json segunda = parte(0.1, 0.6, "firmo.", 3, 9);

    CHECK(revisar(transcripcion({primera, segunda})) == "");
}

TEST_CASE("rechaza una fila del formato actual y dice por qué") {
    const json detectado = {{"speaker", "A"}, {"name", nullptr}};
    const json otro = {{"speaker", "B"}, {"name", nullptr}};
    const auto caso = GENERATE_COPY(values<Caso>({
        {cambiada(actual, {{"timing", "palabra"}}), "timing inválido"},
        {cambiada(actual, {{"timing", "unknown"}}), "evidencia incompatible"},
        {cambiada(sin_tiempo, {{"ambiguous", false}}), "evidencia incompatible"},
        {cambiada(sin_tiempo, {{"overlap", false}}), "evidencia incompatible"},
        {cambiada(actual, {{"speaker", nullptr}}), "atribución nula incompatible"},
        {cambiada(actual, {{"speaker", nullptr}, {"ambiguous", true}, {"name", "Ana"}}), "atribución nula incompatible"},
        {cambiada(actual, {{"speakers_detected", nullptr}}), "speakers_detected debe ser una lista"},
        {cambiada(actual, {{"speakers_detected", {{{"speaker", "C"}, {"name", nullptr}}}}}), "detectado inválido"},
        {cambiada(actual, {{"speakers_detected", {{{"speaker", "A"}}}}}), "detectado inválido"},
        {cambiada(actual, {{"speakers_detected", {{{"speaker", "A"}, {"name", " "}}}}}), "detectado inválido"},
        {cambiada(actual, {{"name", "Ana"}}), "nombre discordante"},
        {cambiada(actual, {{"speakers_detected", {detectado, detectado}}}), "repetidos o desordenados"},
        {cambiada(actual, {{"speakers_detected", {otro, detectado}}}), "repetidos o desordenados"},
        {cambiada(actual, {{"speakers_detected", json::array()}}), "sin actividad detectada"},
        {cambiada(actual, {{"timing", "segment"}, {"speakers_detected", {detectado, otro}}}), "no exclusiva"},
        {cambiada(actual, {{"timing", "segment"}, {"ambiguous", true}}), "no exclusiva"},
        {cambiada(actual, {{"source", nullptr}}), "source inválido"},
        {cambiada(actual, {{"source", {{"segment", 0}, {"start", 0}}}}), "source inválido"},
        {cambiada(actual, {{"source", {{"segment", 0}, {"start", 0.0}, {"end", 9}}}}), "source inválido"},
        {cambiada(actual, {{"source", {{"segment", false}, {"start", 0}, {"end", 9}}}}), "source inválido"},
        {cambiada(actual, {{"source", {{"segment", -1}, {"start", 0}, {"end", 9}}}}), "source inválido"},
        {cambiada(actual, {{"source", {{"segment", 0}, {"start", 9}, {"end", 9}}}}), "source inválido"},
    }));
    CAPTURE(caso.fila);

    CHECK_THAT(revisar(transcripcion({caso.fila})), ContainsSubstring(caso.regla));
}

TEST_CASE("sin lista de detectados no se juzga la atribución") {
    const json fila = cambiada(actual, {{"timing", "segment"}, {"speakers_detected", nullptr}});

    CHECK(violaciones_transcripcion(transcripcion({fila}), 5.0, {"A"}) ==
          std::vector<std::string>{"segments[0]: speakers_detected debe ser una lista"});
}

TEST_CASE("los tramos de texto van en orden y sin pisarse") {
    CHECK_THAT(revisar(transcripcion({parte(0.0, 0.4, "No", 0, 4), parte(0.4, 1.0, "firmo.", 3, 9)})),
               ContainsSubstring("segments[1]: source desordenado o superpuesto"));
}

// ---------- transcription.json contra su asr.json ----------

TEST_CASE("acepta lo que parte el texto de asr.json sin cambiarlo") {
    CHECK(revisar(transcripcion({actual}), &asr) == "");
    CHECK(revisar(transcripcion({parte(0.0, 0.4, "No", 0, 2), parte(0.4, 1.0, "firmo.", 3, 9)}), &asr) == "");
}

TEST_CASE("detecta una transcripción que no corresponde a su asr.json") {
    json sin_source = actual;
    sin_source.erase("source");
    const auto caso = GENERATE_COPY(values<Caso>({
        {cambiada(actual, {{"text", "firmo."}}), "cobertura textual inválida del segmento 0"},
        {cambiada(actual, {{"source", {{"segment", 0}, {"start", 1}, {"end", 9}}}}), "sin correspondencia"},
        {cambiada(actual, {{"source", {{"segment", 0}, {"start", 0}, {"end", 40}}}}), "cobertura textual inválida"},
        {cambiada(actual, {{"source", {{"segment", 3}, {"start", 0}, {"end", 9}}}}), "no cubre exactamente"},
        {cambiada(actual, {{"start", 0.1}}), "intervalo de palabra discordante"},
        {parte(0.0, 0.4, "No", 0, 2), "texto final no cubierto del segmento 0"},
        {cambiada(actual, {{"timing", "segment"}}), "respaldo discordante"},
        {sin_tiempo, "respaldo discordante"},
        {sin_source, "falta el campo 'source'"},
    }));
    CAPTURE(caso.fila);

    CHECK_THAT(revisar(transcripcion({caso.fila}), &asr), ContainsSubstring(caso.regla));
}

TEST_CASE("el respaldo de un segmento lleva su intervalo, y entero") {
    CHECK(revisar(transcripcion({cambiada(actual, {{"timing", "segment"}, {"end", 2.0}})}), &asr) == "");
    CHECK_THAT(revisar(transcripcion({cambiada(parte(0.0, 2.0, "No", 0, 2), {{"timing", "segment"}}),
                                      cambiada(parte(0.0, 2.0, "firmo.", 3, 9), {{"timing", "segment"}})}),
                       &asr),
               ContainsSubstring("respaldo discordante"));
}

TEST_CASE("las palabras no pueden quedar publicadas en orden contrario al de sus tiempos") {
    json invertido = asr;
    invertido["segments"][0]["words"][0] = {{"word", "No"}, {"start", 1.2}, {"end", 1.5}};
    invertido["segments"][0]["words"][1] = {{"word", "firmo."}, {"start", 0.1}, {"end", 0.6}};

    CHECK_THAT(revisar(transcripcion({parte(1.2, 1.5, "No", 0, 2), parte(0.1, 0.6, "firmo.", 3, 9)}), &invertido),
               ContainsSubstring("orden temporal contradictorio"));
}

TEST_CASE("compara contra los tiempos de asr.json recortados al audio") {
    json largo = asr;
    largo["segments"][0]["end"] = 5.4;
    largo["segments"][0]["words"][1]["end"] = 5.3;

    CHECK(revisar(transcripcion({cambiada(actual, {{"end", 5.0}})}), &largo) == "");
}

TEST_CASE("si una palabra quedó fuera del audio, las demás no se usan como tiempos") {
    json afuera = asr;
    afuera["segments"][0]["words"][1] = {{"word", "firmo."}, {"start", 5.2}, {"end", 5.3}};

    CHECK_THAT(revisar(transcripcion({actual}), &afuera), ContainsSubstring("sin correspondencia"));
}

TEST_CASE("el formato anterior no sirve para contrastar con asr.json") {
    json fila = historica;
    fila["text"] = "No firmo.";

    CHECK_THAT(revisar(transcripcion({fila}), &asr), ContainsSubstring("falta el contrato actual de trazabilidad"));
}

// ---------- «Completado»: la transcripción vigente se puede leer ----------

TEST_CASE("da por completa una transcripción que la app puede leer") {
    CHECK(violaciones_completado(transcripcion({actual})).empty());
    CHECK(violaciones_completado(transcripcion({sin_tiempo})).empty());
    // Del formato anterior solo se mira lo que se va a leer: ni el orden, ni las etiquetas, ni campos de más.
    const json suelta = cambiada(historica, {{"start", 0.5}, {"speaker", "Z"}, {"extra", 1}});
    CHECK(violaciones_completado(transcripcion({historica, suelta})).empty());
}

TEST_CASE("no da por completa una transcripción que la app no puede leer") {
    json sin_texto = historica;
    sin_texto.erase("text");
    const auto datos = GENERATE_COPY(values<json>({
        json::array(),
        json::object(),
        transcripcion({}),
        transcripcion({7}),
        transcripcion({sin_texto}),
        transcripcion({cambiada(historica, {{"text", "  "}})}),
        transcripcion({cambiada(historica, {{"start", nullptr}})}),
        transcripcion({cambiada(historica, {{"start", -1.0}})}),
        transcripcion({cambiada(historica, {{"start", "1"}})}),
        transcripcion({cambiada(historica, {{"end", 1.0}})}),
        transcripcion({cambiada(historica, {{"speaker", 3}})}),
        transcripcion({cambiada(historica, {{"name", false}})}),
        transcripcion({cambiada(historica, {{"overlap", nullptr}})}),
        transcripcion({cambiada(historica, {{"ambiguous", nullptr}})}),
        transcripcion({cambiada(actual, {{"source", nullptr}})}),
    }));
    CAPTURE(datos);

    CHECK_FALSE(violaciones_completado(datos).empty());
}

// ---------- speakers.json ----------

namespace {

const json fichas = json::parse(R"({"SPEAKER_00":{"name":"Lidia","clip_start":0.0,"clip_end":2.0},
                                    "SPEAKER_01":{"name":null,"clip_start":3.0,"clip_end":5.0}})");

std::string revisar_fichas(const json& datos) {
    return juntas(violaciones_speakers(datos, 10.0, {"SPEAKER_00", "SPEAKER_01"}));
}

struct Cambio {
    std::function<void(json&)> hacer;
    const char* regla;
};

}  // namespace

TEST_CASE("acepta un speakers.json con una ficha por voz") { CHECK(revisar_fichas(fichas) == ""); }

TEST_CASE("rechaza un speakers.json y dice por qué") {
    const auto cambio = GENERATE(values<Cambio>({
        {[](json& d) { d.erase("SPEAKER_01"); }, "falta la etiqueta 'SPEAKER_01'"},
        {[](json& d) { d["SPEAKER_09"] = d["SPEAKER_00"]; }, "'SPEAKER_09' no está"},
        {[](json& d) { d["SPEAKER_00"] = 3; }, "SPEAKER_00: no es un objeto"},
        {[](json& d) { d["SPEAKER_00"]["extra"] = 1; }, "campo no permitido 'extra'"},
        {[](json& d) { d["SPEAKER_00"].erase("name"); }, "falta el campo 'name'"},
        {[](json& d) { d["SPEAKER_00"]["name"] = ""; }, "'name' vacío"},
        {[](json& d) { d["SPEAKER_00"]["clip_end"] = 11.0; }, "supera la duración"},
        {[](json& d) { d["SPEAKER_00"]["clip_start"] = 2.0; }, "clip_start < clip_end"},
        {[](json& d) { d["SPEAKER_00"]["clip_start"] = -0.5; }, "clip_start < clip_end"},
        {[](json& d) { d["SPEAKER_00"]["clip_start"] = 0.1234; }, "más de 3 decimales"},
        {[](json& d) { d["SPEAKER_00"]["clip_start"] = "0"; }, "'clip_start' no es un número finito"},
    }));
    json datos = fichas;
    cambio.hacer(datos);
    CAPTURE(datos);

    CHECK_THAT(revisar_fichas(datos), ContainsSubstring(cambio.regla));
}

TEST_CASE("rechaza un speakers.json que no es un objeto") {
    CHECK_THAT(revisar_fichas(json::array()), ContainsSubstring("no es un objeto JSON"));
}
