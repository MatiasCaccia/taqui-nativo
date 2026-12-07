// De tokens de Whisper a asr.json. Los valores esperados salen de seguir a mano las reglas de openai-whisper.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

#include "motores/palabras.h"

using Catch::Matchers::ContainsSubstring;
using taqui::motores::armar_asr;
using taqui::motores::SegmentoCrudo;
using taqui::motores::Token;
using taqui::motores::Vocabulario;

namespace {

constexpr Vocabulario vocabulario{50257, 50364};
constexpr int comienzo = 50364;

Token marca(int ms) { return {comienzo + ms / 20, "[_TT_]", -1}; }
Token palabra(const char* texto, int centesimas) { return {100, texto, centesimas}; }

std::string asr(const std::vector<SegmentoCrudo>& segmentos) { return armar_asr(segmentos, vocabulario).dump(); }

}  // namespace

TEST_CASE("La puntuación se pega a su palabra y el segmento termina donde termina la última", "[palabras]") {
    CHECK(asr({{0, 2000, " Hola, mundo.",
                {{comienzo, "[_BEG_]", -1}, palabra(" Hola", 50), palabra(",", 60), palabra(" mundo", 120),
                 palabra(".", 130), marca(2000)}}}) ==
          R"({"language":"es","segments":[{"start":0.0,"end":1.2,"text":"Hola, mundo.","words":[)"
          R"({"word":"Hola,","start":0.0,"end":0.5},{"word":"mundo.","start":0.6,"end":1.2}]}]})");
}

TEST_CASE("Una palabra sin duración dura 20 ms, sin pasarse del segmento", "[palabras]") {
    CHECK(asr({{0, 2000, " a b c", {palabra(" a", 100), palabra(" b", 100), palabra(" c", 200), marca(2000)}}}) ==
          R"({"language":"es","segments":[{"start":0.0,"end":2.0,"text":"a b c","words":[)"
          R"({"word":"a","start":0.0,"end":1.0},{"word":"b","start":1.0,"end":1.02},{"word":"c","start":1.0,"end":2.0}]}]})");
    CHECK(asr({{0, 2000, " a b", {palabra(" a", 100), palabra(" b", 100), marca(2000)}}}) ==
          R"({"language":"es","segments":[{"start":0.0,"end":1.0,"text":"a b","words":[)"
          R"({"word":"a","start":0.0,"end":1.0},{"word":"b","start":0.98,"end":1.0}]}]})");
}

TEST_CASE("La ventana sale de la marca que cierra el segmento", "[palabras]") {
    CHECK(asr({{30000, 31000, " ya", {palabra(" ya", 3050), marca(1000)}}}) ==
          R"({"language":"es","segments":[{"start":30.0,"end":30.5,"text":"ya","words":[)"
          R"({"word":"ya","start":30.0,"end":30.5}]}]})");
}

TEST_CASE("Después de un punto, una palabra demasiado larga se acorta desde el principio", "[palabras]") {
    CHECK(asr({{0, 7000, " fin. luego ya",
                {palabra(" fin", 20), palabra(".", 40), palabra(" luego", 600), palabra(" ya", 620), marca(7000)}}}) ==
          R"({"language":"es","segments":[{"start":0.0,"end":6.2,"text":"fin. luego ya","words":[)"
          R"({"word":"fin.","start":0.0,"end":0.2},{"word":"luego","start":5.6,"end":6.0},{"word":"ya","start":6.0,"end":6.2}]}]})");
}

TEST_CASE("Un carácter repartido en dos tokens queda entero en su palabra", "[palabras]") {
    CHECK(asr({{0, 1000, " año", {palabra(" a\xC3", 20), palabra("\xB1o", 60), marca(1000)}}}) ==
          R"({"language":"es","segments":[{"start":0.0,"end":0.6,"text":"año","words":[)"
          R"({"word":"año","start":0.0,"end":0.6}]}]})");
}

TEST_CASE("Sin marcas DTW o sin la marca de cierre no hay resultado", "[palabras]") {
    CHECK_THROWS_WITH(asr({{0, 1000, " a", {palabra(" a", -1), marca(1000)}}}), ContainsSubstring("DTW"));
    CHECK_THROWS_WITH(asr({{0, 1000, " a", {palabra(" a", 20)}}}), ContainsSubstring("marca"));
    CHECK_THROWS_WITH(asr({{0, 1000, " hay texto", {marca(1000)}}}), ContainsSubstring("tokens"));
    CHECK(asr({{0, 1000, "  ", {marca(1000)}}}) == R"({"language":"es","segments":[]})");
}

TEST_CASE("Las palabras no pasan de un segmento a otro aunque compartan la ventana", "[palabras]") {
    // Los dos segmentos son de la ventana que empieza en 1,18 s; el segundo arranca sin espacio.
    CHECK(asr({{1180, 1580, " el", {palabra(" el", 158), marca(400)}},
               {1580, 1780, "ya", {palabra("ya", 178), marca(600)}}}) ==
          R"({"language":"es","segments":[{"start":1.18,"end":1.58,"text":"el","words":[)"
          R"({"word":"el","start":1.18,"end":1.58}]},{"start":1.58,"end":1.78,"text":"ya","words":[)"
          R"({"word":"ya","start":1.58,"end":1.78}]}]})");
}
