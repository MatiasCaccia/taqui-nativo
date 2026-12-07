// Qué entradas rechaza `asociar`. Los casos salen de tests/asociacion/test_contrato_entradas.py.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <limits>
#include <optional>
#include <string>

#include "nucleo/asociacion.h"

using nlohmann::json;
using taqui::nucleo::ErrorAsociacion;
using Catch::Matchers::ContainsSubstring;

namespace {

const json voces = json::parse(R"({"segments":[{"start":0.5,"end":3.0,"speaker":"SPEAKER_00"},
                                               {"start":2.0,"end":4.0,"speaker":"SPEAKER_01"}]})");
const json texto = json::parse(R"({"language":"es","segments":[
    {"start":1.0,"end":1.5,"text":"hola","words":[{"word":"hola","start":1.0,"end":1.5}]}]})");

/// El rechazo de las entradas, o nada si las acepta.
std::optional<ErrorAsociacion> rechazo(const json& asr, const json& diarizacion, double duracion = 10.0) {
    try {
        taqui::nucleo::asociar(asr, diarizacion, duracion);
    } catch (const ErrorAsociacion& error) {
        return error;
    }
    return std::nullopt;
}

json con(json base, const char* donde, const json& valor) {
    base[json::json_pointer(donde)] = valor;
    return base;
}

json sin(json base, const char* donde, const char* clave) {
    base[json::json_pointer(donde)].erase(clave);
    return base;
}

}  // namespace

TEST_CASE("acepta entradas que cumplen los contratos") {
    CHECK_FALSE(rechazo(texto, voces));
    CHECK_FALSE(rechazo(texto, json::parse(R"({"segments":[]})")));
}

TEST_CASE("rechaza un turno que termina después del audio y dice cuál") {
    const auto error = rechazo(texto, con(voces, "/segments/1/end", 10.01));

    REQUIRE(error);
    CHECK(error->paso() == "diarizacion");
    REQUIRE(error->violaciones().size() == 1);
    CHECK_THAT(error->violaciones()[0], ContainsSubstring("segments[1]") && ContainsSubstring("supera la duración"));
    CHECK_THAT(error->what(), ContainsSubstring("diarization.json no cumple el contrato (1 violaciones"));
}

TEST_CASE("rechaza una diarización que no cumple el contrato") {
    json invertidas = voces;
    invertidas["segments"] = {voces["segments"][1], voces["segments"][0]};
    const auto mala = GENERATE_COPY(values<json>({
        json::array(),
        json::object(),
        json{{"segments", 3}},
        con(voces, "/extra", 1),
        con(voces, "/segments/0", 7),
        con(voces, "/segments/0/confianza", 0.9),
        sin(voces, "/segments/0", "speaker"),
        con(voces, "/segments/0/speaker", ""),
        con(voces, "/segments/0/speaker", "  "),
        con(voces, "/segments/0/start", -0.1),
        con(voces, "/segments/0/end", 0.5),
        con(voces, "/segments/0/start", true),
        con(voces, "/segments/0/start", std::numeric_limits<double>::infinity()),
        invertidas,
    }));
    CAPTURE(mala);

    const auto error = rechazo(texto, mala);

    REQUIRE(error);
    CHECK(error->paso() == "diarizacion");
    CHECK_FALSE(error->violaciones().empty());
}

TEST_CASE("informa todos los problemas, cada uno con su ubicación") {
    const auto error = rechazo(texto, con(con(voces, "/extra", 1), "/segments/1/speaker", 4));

    REQUIRE(error);
    REQUIRE(error->violaciones().size() == 2);
    CHECK_THAT(error->violaciones()[0], ContainsSubstring("raíz") && ContainsSubstring("'extra'"));
    CHECK_THAT(error->violaciones()[1], ContainsSubstring("segments[1]") && ContainsSubstring("'speaker'"));
}

// ---------- asr.json ----------

TEST_CASE("rechaza un asr.json que no cumple el contrato") {
    const auto malo = GENERATE_COPY(values<json>({
        json::array(),
        sin(texto, "", "language"),
        con(texto, "/language", ""),
        sin(texto, "", "segments"),
        con(texto, "/segments", 3),
        con(texto, "/segments/0", 7),
        con(texto, "/segments/0/text", " "),
        con(texto, "/segments/0/text", " 　"),
        con(texto, "/segments/0/start", 2.0),
        con(texto, "/segments/0/start", -1),
        con(texto, "/segments/0/start", nullptr),  // un solo extremo nulo no vale
        sin(texto, "/segments/0", "end"),
        sin(texto, "/segments/0", "words"),
        con(texto, "/segments/0/words/0", "hola"),
        con(texto, "/segments/0/words/0/word", ""),
        con(texto, "/segments/0/words/0/start", std::numeric_limits<double>::quiet_NaN()),
        con(texto, "/segments/0/words/0/end", nullptr),
    }));
    CAPTURE(malo);

    const auto error = rechazo(malo, voces);

    REQUIRE(error);
    CHECK(error->paso() == "asr");
    CHECK_FALSE(error->violaciones().empty());
    CHECK_THAT(error->what(), ContainsSubstring("asr.json no cumple el contrato"));
}

TEST_CASE("acepta un fin que pasa el audio dentro del margen de un segundo") {
    CHECK_FALSE(rechazo(con(con(texto, "/segments/0/end", 11.0), "/segments/0/words/0/end", 10.4), voces));
}

TEST_CASE("rechaza un fin que pasa el audio por más del margen y dice dónde") {
    const auto error = rechazo(con(texto, "/segments/0/end", 11.5), voces);

    REQUIRE(error);
    REQUIRE(error->violaciones().size() == 1);
    CHECK_THAT(error->violaciones()[0], ContainsSubstring("segments[0]") && ContainsSubstring("margen de 1.0 s"));
}

TEST_CASE("acepta un segmento sin palabras o sin intervalo") {
    CHECK_FALSE(rechazo(con(texto, "/segments/0/words", json::array()), voces));
    CHECK_FALSE(rechazo(con(con(texto, "/segments/0/start", nullptr), "/segments/0/end", nullptr), voces));
}

TEST_CASE("rechaza un asr.json sin ningún segmento") {
    const auto error = rechazo(con(texto, "/segments", json::array()), voces);

    REQUIRE(error);
    CHECK(error->paso() == "asr");
    CHECK_THAT(error->what(), ContainsSubstring("sin habla transcrita"));
}

TEST_CASE("con las dos entradas mal, informa primero la diarización") {
    const auto error = rechazo(json::array(), json::array());

    REQUIRE(error);
    CHECK(error->paso() == "diarizacion");
}
