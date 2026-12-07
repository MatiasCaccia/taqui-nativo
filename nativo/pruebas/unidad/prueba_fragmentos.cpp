// Fragmentos y nombres. Los casos salen de tests/asociacion/test_fragmentos.py y test_etiquetado.py; el orden de los
// fragmentos es propio (del más largo al más corto).
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "nucleo/fragmentos.h"
#include "nucleo/nombres.h"
#include "nucleo/turnos.h"

using nlohmann::json;
using taqui::nucleo::Origen;

namespace {

struct T {
    double ini, fin;
    const char* voz;
};
struct P {
    const char* texto;
    double ini, fin;
};

json diarizacion(const std::vector<T>& turnos) {
    json lista = json::array();
    for (const auto& t : turnos) lista.push_back({{"start", t.ini}, {"end", t.fin}, {"speaker", t.voz}});
    return {{"segments", lista}};
}

json segmento(const std::vector<P>& ps) {
    std::string texto;
    json palabras = json::array();
    for (const auto& p : ps) {
        texto += (texto.empty() ? "" : " ") + std::string(p.texto);
        palabras.push_back({{"word", p.texto}, {"start", p.ini}, {"end", p.fin}});
    }
    return {{"start", ps.front().ini}, {"end", ps.back().fin}, {"text", texto}, {"words", palabras}};
}

json asr(const std::vector<json>& segmentos = {segmento({{"hola", 0.0, 0.3}})}) {
    return {{"language", "es"}, {"segments", segmentos}};
}

std::vector<taqui::nucleo::Voz> voces(const std::vector<T>& turnos, double duracion, const json& texto = asr()) {
    return taqui::nucleo::voces(texto, diarizacion(turnos), duracion);
}

const taqui::nucleo::Voz& la(const std::vector<taqui::nucleo::Voz>& todas, const std::string& etiqueta) {
    return *std::find_if(todas.begin(), todas.end(), [&](const auto& v) { return v.etiqueta == etiqueta; });
}

std::vector<std::pair<int, int>> tiempos(const taqui::nucleo::Voz& voz) {
    std::vector<std::pair<int, int>> salida;
    for (const auto& f : voz.fragmentos)
        salida.emplace_back(static_cast<int>(f.intervalo.ini), static_cast<int>(f.intervalo.fin));
    return salida;
}

using Tiempos = std::vector<std::pair<int, int>>;

/// Turnos de `voz` con los largos dados, separados por turnos de un segundo de `otra` que los tocan.
std::pair<std::vector<T>, double> separados(const char* voz, const char* otra, const std::vector<double>& largos) {
    std::vector<T> turnos;
    double t = 0;
    for (const double largo : largos) {
        turnos.push_back({t, t + largo, voz});
        turnos.push_back({t + largo, t + largo + 1, otra});
        t += largo + 1;
    }
    return {turnos, t};
}

}  // namespace

TEST_CASE("un tramo solo es donde habla una sola voz; los turnos de una voz que se tocan se unen") {
    const taqui::nucleo::Turnos turnos(
        diarizacion({{0.0, 2.0, "A"}, {1.5, 3.0, "B"}, {2.0, 4.0, "A"}, {5.0, 6.0, "C"}, {5.5, 5.8, "D"}})["segments"]);

    const auto solos = taqui::nucleo::tramos_solos(turnos);

    std::string escrito;
    for (const auto& [voz, tramos] : solos) {
        escrito += voz + ":";
        for (const auto& t : tramos) escrito += std::to_string(t.ini) + "-" + std::to_string(t.fin) + " ";
    }
    CHECK(escrito == "A:0-1500 3000-4000 B:C:5000-5500 5800-6000 D:");
}

TEST_CASE("los candidatos duran al menos la media de los tramos solos y 5 s, del más largo al más corto") {
    const auto [turnos, fin] = separados("SPEAKER_00", "SPEAKER_01", {2, 4, 6, 8, 30});
    const auto uno = la(voces(turnos, fin), "SPEAKER_00");
    CHECK(tiempos(uno) == Tiempos{{31500, 46500}});  // el de 30 s (24 a 54 s), recortado a sus 15 s centrales
    CHECK(uno.origen == Origen::candidatos);
    CHECK_FALSE(uno.fragmentos[0].superpuesto);

    const auto [varios, hasta] = separados("SPEAKER_00", "SPEAKER_01", {6, 7, 8, 9, 10, 6, 7, 8});
    // Media 7,625 s: quedan 10, 9, 8 y 8; los dos de 8 s, por inicio.
    CHECK(tiempos(la(voces(varios, hasta), "SPEAKER_00")) ==
          Tiempos{{34000, 44000}, {24000, 33000}, {15000, 23000}, {60000, 68000}});
}

TEST_CASE("sin candidatos, el tramo solo más largo; si nunca habla sola, su turno más largo, con aviso") {
    const auto [turnos, fin] = separados("SPEAKER_00", "SPEAKER_01", {3, 4});
    const auto corto = la(voces(turnos, fin), "SPEAKER_00");
    CHECK(corto.origen == Origen::tramo_solo_mas_largo);
    CHECK(tiempos(corto) == Tiempos{{4000, 8000}});

    const auto tapada = la(voces({{0.0, 20.0, "SPEAKER_00"}, {2.0, 4.0, "SPEAKER_01"}, {6.0, 9.0, "SPEAKER_01"}}, 25.0),
                           "SPEAKER_01");
    CHECK(tapada.origen == Origen::turno_mas_largo);
    CHECK(tiempos(tapada) == Tiempos{{6000, 9000}});
    CHECK(tapada.fragmentos[0].superpuesto);

    const auto larga = la(voces({{0.0, 50.0, "SPEAKER_00"}, {10.0, 40.0, "SPEAKER_01"}}, 60.0), "SPEAKER_01");
    CHECK(tiempos(larga) == Tiempos{{17500, 32500}});
}

TEST_CASE("el texto del fragmento son las palabras cuyo punto medio cae adentro") {
    // Fragmento de 47,5 a 62,5 s: entra la de punto medio 47,5; quedan afuera la de 47,4 y la de 62,5.
    const json texto = asr({segmento({{"antes", 47.0, 47.8}, {"borde", 47.3, 47.7}, {"dentro", 50.0, 51.0}}),
                            segmento({{"despues", 62.3, 62.7}})});
    const auto fragmento = voces({{40.0, 70.0, "SPEAKER_00"}}, 80.0, texto)[0].fragmentos[0];
    CHECK(fragmento.texto == "borde dentro");
    CHECK_FALSE(fragmento.texto_incierto);

    const json sin_palabras = asr({{{"start", 1.0}, {"end", 2.0}, {"text", " mmm "}, {"words", json::array()}}});
    const auto otro = voces({{0.0, 9.0, "SPEAKER_00"}}, 10.0, sin_palabras)[0].fragmentos[0];
    CHECK(otro.texto == "mmm");
    CHECK(otro.texto_incierto);
}

TEST_CASE("las voces van de la que más habla a la que menos, y a igualdad por etiqueta") {
    const auto todas = voces({{0.0, 3.0, "C"}, {3.0, 9.0, "B"}, {9.0, 12.0, "A"}}, 20.0);
    CHECK(todas[0].etiqueta == "B");
    CHECK(todas[0].tiempo_habla == 6000);
    CHECK(todas[1].etiqueta == "A");
    CHECK(todas[2].etiqueta == "C");
    CHECK(voces({}, 5.0).empty());
}

TEST_CASE("un nombre queda sin espacios de más, y vacío es ninguno") {
    const auto [escrito, esperado] = GENERATE(table<const char*, const char*>(
        {{"  Lidia  ", "Lidia"}, {"Ana   María", "Ana María"}, {"\tBerto\n", "Berto"}, {" Eva Sol", "Eva Sol"}}));
    CHECK(taqui::nucleo::normalizar_nombre(escrito) == esperado);
    CHECK_FALSE(taqui::nucleo::normalizar_nombre(""));
    CHECK_FALSE(taqui::nucleo::normalizar_nombre("  \t "));
}

TEST_CASE("el mismo nombre sin distinguir mayúsculas es la misma persona, con la primera forma") {
    const auto nombres = taqui::nucleo::unificar_nombres(
        {"B", "A", "C", "D", "E", "F"}, {{"A", "Ana"}, {"B", "ana "}, {"C", "MARTÍN"}, {"D", "martín"}, {"E", "Martin"}});
    CHECK(nombres == taqui::nucleo::Nombres{{"A", "ana"}, {"B", "ana"}, {"C", "MARTÍN"}, {"D", "MARTÍN"},
                                            {"E", "Martin"}, {"F", std::nullopt}});
    // Como `str.casefold`: «ß» es «ss».
    CHECK(taqui::nucleo::unificar_nombres({"A", "B"}, {{"A", "Strauß"}, {"B", "STRAUSS"}}).at("B") == "Strauß");
}

TEST_CASE("poner nombres solo completa los nombres de la transcripción") {
    const json antes = json::parse(R"({"segments":[
        {"start":0,"end":1,"speaker":"A","name":null,"text":"Hola","speakers_detected":[{"speaker":"A","name":null},{"speaker":"B","name":null}]},
        {"start":null,"end":null,"speaker":null,"name":null,"text":"eh","speakers_detected":null}]})");
    json despues = antes;

    taqui::nucleo::poner_nombres(despues, {{"A", "Lidia"}, {"B", std::nullopt}});

    json esperado = antes;
    esperado["segments"][0]["name"] = "Lidia";
    esperado["segments"][0]["speakers_detected"][0]["name"] = "Lidia";
    CHECK(despues == esperado);
}
