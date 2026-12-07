// Qué devuelve `asociar`. Los casos salen de las pruebas de tests/asociacion/ de la app en Python.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "nucleo/asociacion.h"
#include "nucleo/contrato.h"

using nlohmann::json;

namespace {

struct P {  // palabra
    const char* texto;
    double ini, fin;
};

json palabras(const std::vector<P>& ps) {
    json salida = json::array();
    for (const auto& p : ps) salida.push_back({{"word", p.texto}, {"start", p.ini}, {"end", p.fin}});
    return salida;
}

json segmento(const std::string& texto, const std::vector<P>& ps, json ini, json fin) {
    return {{"start", std::move(ini)}, {"end", std::move(fin)}, {"text", texto}, {"words", palabras(ps)}};
}

/// Segmento cuyo texto e intervalo salen de sus palabras.
json segmento(const std::vector<P>& ps) {
    std::string texto;
    for (const auto& p : ps) texto += (texto.empty() ? "" : " ") + std::string(p.texto);
    return segmento(texto, ps, ps.front().ini, ps.back().fin);
}

struct T {  // turno
    double ini, fin;
    const char* voz;
};

/// Asocia y, de paso, exige que lo devuelto cumpla el contrato de salida contra su `asr.json`.
json asociar(const std::vector<json>& segmentos, const std::vector<T>& turnos, double duracion = 5.0) {
    json voces = json::array();
    std::set<std::string> etiquetas;
    for (const auto& t : turnos) {
        voces.push_back({{"start", t.ini}, {"end", t.fin}, {"speaker", t.voz}});
        etiquetas.insert(t.voz);
    }
    const json asr = {{"language", "es"}, {"segments", segmentos}};
    const json salida = taqui::nucleo::asociar(asr, {{"segments", voces}}, duracion).transcripcion;
    CHECK(taqui::nucleo::violaciones_transcripcion(salida, duracion, etiquetas, &asr) == std::vector<std::string>{});
    return salida.at("segments");
}

using Resumen = std::vector<std::pair<std::string, std::string>>;

/// Hablante (o «-» si no hay) y texto de cada intervención.
Resumen resumen(const json& intervenciones) {
    Resumen salida;
    for (const auto& i : intervenciones)
        salida.emplace_back(i["speaker"].is_null() ? "-" : i["speaker"].get<std::string>(), i["text"].get<std::string>());
    return salida;
}

/// Hablante, `overlap` (o «-» si no se sabe) y `ambiguous` de cada intervención.
using Marcas = std::vector<std::tuple<std::string, std::string, bool>>;

Marcas marcas(const json& intervenciones) {
    Marcas salida;
    for (const auto& i : intervenciones)
        salida.emplace_back(i["speaker"].is_null() ? "-" : i["speaker"].get<std::string>(),
                            i["overlap"].is_null() ? "-" : i["overlap"].get<bool>() ? "sí" : "no",
                            i["ambiguous"].get<bool>());
    return salida;
}

json detectados(const std::vector<const char*>& voces) {
    json salida = json::array();
    for (const auto* voz : voces) salida.push_back({{"speaker", voz}, {"name", nullptr}});
    return salida;
}

}  // namespace

TEST_CASE("dos hablantes que alternan") {
    const auto salida = asociar(
        {segmento({{"Arrancamos", 0.6, 1.2}, {"con", 1.2, 1.4}, {"el", 1.4, 1.5}, {"presupuesto.", 1.5, 2.6}}),
         segmento({{"De", 3.6, 3.8}, {"acuerdo.", 3.8, 4.5}}), segmento({{"Cerramos", 6.6, 7.4}, {"acá.", 7.4, 8.0}})},
        {{0.5, 3.0, "SPEAKER_00"}, {3.5, 6.0, "SPEAKER_01"}, {6.5, 9.0, "SPEAKER_00"}}, 10.0);

    CHECK(resumen(salida) == Resumen{{"SPEAKER_00", "Arrancamos con el presupuesto."},
                                     {"SPEAKER_01", "De acuerdo."},
                                     {"SPEAKER_00", "Cerramos acá."}});
    CHECK(marcas(salida) == Marcas{{"SPEAKER_00", "no", false},
                                   {"SPEAKER_01", "no", false},
                                   {"SPEAKER_00", "no", false}});
}

TEST_CASE("corta cuando cambia el hablante dentro de un segmento") {
    const auto salida =
        asociar({segmento({{"Vos", 0.2, 0.6}, {"decís", 0.6, 1.9}, {"Sí,", 2.1, 2.5}, {"claro.", 2.5, 3.0}})},
                {{0.0, 2.0, "SPEAKER_00"}, {2.0, 4.0, "SPEAKER_01"}});

    CHECK(resumen(salida) == Resumen{{"SPEAKER_00", "Vos decís"}, {"SPEAKER_01", "Sí, claro."}});
}

TEST_CASE("cada palabra va al hablante que más la cubre") {
    const auto salida =
        asociar({segmento({{"palabra", 2.0, 2.4}})}, {{0.0, 2.1, "SPEAKER_00"}, {2.1, 4.0, "SPEAKER_01"}});

    CHECK(resumen(salida) == Resumen{{"SPEAKER_01", "palabra"}});
}

TEST_CASE("corta en cada segmento de Whisper") {
    const auto salida = asociar({segmento({{"Uno.", 0.5, 1.0}}), segmento({{"Dos.", 2.0, 2.5}})}, {{0.0, 5.0, "A"}});

    CHECK(resumen(salida) == Resumen{{"A", "Uno."}, {"A", "Dos."}});
}

TEST_CASE("una palabra lejos de todo turno queda sin hablante") {
    const auto salida = asociar({segmento({{"Hola.", 3.0, 3.5}})}, {{0.0, 1.0, "A"}});

    CHECK(resumen(salida) == Resumen{{"-", "Hola."}});
    CHECK(salida[0]["speakers_detected"] == json::array());
}

TEST_CASE("una intervención lleva sus tiempos, su texto literal y de dónde salió") {
    const auto salida = asociar({segmento({{" hola", 1.23456, 1.8}})}, {{1.0, 3.0, "A"}});

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["start"] == 1.235);
    CHECK(salida[0]["end"] == 1.8);
    CHECK(salida[0]["text"] == "hola");
    CHECK(salida[0]["name"].is_null());
    CHECK(salida[0]["timing"] == "word");
    CHECK(salida[0]["speakers_detected"] == detectados({"A"}));
    CHECK(salida[0]["source"] == json{{"segment", 0}, {"start", 1}, {"end", 5}});
}

TEST_CASE("la puntuación y los espacios quedan literales, con posiciones contadas en caracteres") {
    const auto salida =
        asociar({segmento("  ¿Sí?  De\tacuerdo.  ",
                          {{"¿", 0, 0.1}, {"Sí", 0.1, 0.4}, {"?", 0.4, 0.5}, {"De acuerdo.", 0.6, 1.5}}, 0, 2)},
                {{0, 0.5, "A"}, {0.5, 2, "B"}});

    CHECK(resumen(salida) == Resumen{{"A", "¿Sí?"}, {"B", "De\tacuerdo."}});
    CHECK(salida[0]["source"] == json{{"segment", 0}, {"start", 2}, {"end", 6}});
    CHECK(salida[1]["source"] == json{{"segment", 0}, {"start", 8}, {"end", 19}});
}

TEST_CASE("si las palabras no reproducen el texto, queda el segmento entero") {
    const auto [texto, ws] = GENERATE(table<const char*, std::vector<const char*>>({
        {"No, no firmamos.", {"no", "firmamos."}},
        {"No firmamos.", {"Sí", "firmamos."}},
        {"No firmamos.", {"No", "No", "firmamos."}},
        {"abc", {"a", "bc"}},
        {"sí", {"s", "í"}},      // no se parte una palabra, tampoco entre letras con tilde
        {"añ٣", {"añ", "٣"}},    // ni antes de un dígito que no es latino
        {"1,25", {"1", "25"}},
        {"a b", {"ab"}},
        {"No firmamos.", {}},
    }));
    std::vector<P> ps;
    for (std::size_t i = 0; i < ws.size(); ++i) {
        const double corrido = 0.2 * static_cast<double>(i);
        ps.push_back({ws[i], 0.2 + corrido, 0.4 + corrido});
    }
    CAPTURE(texto);

    const auto salida = asociar({segmento(texto, ps, 0, 2)}, {{0, 2, "A"}});

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["text"] == texto);
    CHECK(salida[0]["timing"] == "segment");
}

TEST_CASE("un segmento sin palabras se atribuye entero") {
    const auto salida = asociar({segmento(" mmm ", {}, 1.0, 2.0)}, {{0.0, 5.0, "A"}});

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["start"] == 1.0);
    CHECK(salida[0]["end"] == 2.0);
    CHECK(salida[0]["text"] == "mmm");
    CHECK(salida[0]["speaker"] == "A");
    CHECK(salida[0]["timing"] == "segment");
    CHECK(salida[0]["source"] == json{{"segment", 0}, {"start", 1}, {"end", 4}});
}

TEST_CASE("en un segmento entero, detectar voces no es atribuirlas") {
    struct Caso {
        std::vector<T> turnos;
        const char* voz;
        const char* superpuesto;
        std::vector<const char*> vistas;
    };
    const auto [turnos, voz, superpuesto, vistas] = GENERATE(values<Caso>({
        {{{0, 2, "A"}}, "A", "no", {"A"}},
        {{{0, 1, "A"}, {1, 2, "B"}}, "-", "no", {"A", "B"}},
        {{{0, 2, "A"}, {0.5, 1.5, "B"}, {1, 2, "C"}}, "-", "sí", {"A", "B", "C"}},
        {{{0, 1, "A"}}, "-", "no", {"A"}},
        {{{0, 2, "A"}, {1.99, 2, "B"}}, "-", "no", {"A", "B"}},
        {{}, "-", "no", {}},
    }));

    const auto salida = asociar({segmento("No firmo.", {{"firmo.", 0.5, 1.0}}, 0, 2)}, turnos);

    CHECK(resumen(salida) == Resumen{{voz, "No firmo."}});
    CHECK(marcas(salida) == Marcas{{voz, superpuesto, std::string(voz) == "-"}});
    CHECK(salida[0]["speakers_detected"] == detectados(vistas));
}

TEST_CASE("turnos de la misma voz que se tocan cuentan como uno") {
    const auto salida = asociar({segmento("mmm", {}, 0.5, 2.5)}, {{0, 1, "A"}, {1, 3, "A"}});

    CHECK(resumen(salida) == Resumen{{"A", "mmm"}});
}

TEST_CASE("el intervalo envuelve todas las palabras sin reordenarlas") {
    const auto [ps, ini, fin] = GENERATE(table<std::vector<P>, double, double>({
        {{{"primero", 2.0, 2.5}, {"segundo", 1.0, 1.5}}, 1.0, 2.5},
        {{{"primero", 1.0, 3.0}, {"segundo", 1.5, 2.0}}, 1.0, 3.0},
        {{{"primero", 2.0, 3.0}, {"segundo", 1.0, 4.0}, {"tercero", 2.5, 3.5}}, 1.0, 4.0},
    }));
    auto seg = segmento(ps);
    seg["start"] = ini;
    seg["end"] = fin;

    const auto salida = asociar({seg}, {{0.0, 5.0, "A"}});

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["start"] == ini);
    CHECK(salida[0]["end"] == fin);
    CHECK(salida[0]["text"] == seg["text"]);
    CHECK(salida[0]["speaker"] == "A");
    CHECK(salida[0]["ambiguous"] == false);
}

TEST_CASE("si cortar por hablante invirtiera el orden, queda el segmento entero") {
    const auto salida =
        asociar({segmento("No firmo.", {{"No", 1.2, 1.5}, {"firmo.", 0.1, 0.6}}, 0, 2)}, {{0, 1, "A"}, {1, 2, "B"}});

    CHECK(resumen(salida) == Resumen{{"-", "No firmo."}});
    CHECK(salida[0]["timing"] == "segment");
}

TEST_CASE("un intervalo menor que un milisegundo no se pierde al redondear") {
    const auto [ini, fin, esperado_ini, esperado_fin] = GENERATE(table<double, double, double, double>({
        {0.2001, 0.2002, 0.2, 0.201},
        {0.1996, 0.2004, 0.199, 0.201},
        {9.9999, 10.0002, 9.999, 10.0},
    }));

    const auto salida = asociar({segmento({{"sí", ini, fin}})}, {{0, 10, "A"}}, 10.0);

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["start"] == esperado_ini);
    CHECK(salida[0]["end"] == esperado_fin);
}

TEST_CASE("redondea los empates como Python") {
    // round(1.0625, 3) == 1.062 (empate exacto, al par) y round(1.0005, 3) == 1.0 (el binario queda por debajo).
    const auto salida = asociar({segmento({{"a", 1.0005, 1.0625}})}, {{0, 5, "A"}});

    CHECK(salida[0]["start"] == 1.0);
    CHECK(salida[0]["end"] == 1.062);
}

TEST_CASE("lo que pasa el final del audio se recorta, y la evidencia que se pierde no atribuye") {
    struct Caso {
        std::vector<P> ps;
        json ini, fin;
        const char* timing;
        json esperado_ini, esperado_fin;
    };
    const auto caso = GENERATE(values<Caso>({
        {{{"No", 4.2, 4.5}, {"todavía.", 5.1, 5.2}}, 4, 5.3, "segment", 4.0, 5.0},
        {{{"No", 5.1, 5.2}, {"todavía.", 5.2, 5.3}}, 4, 5.4, "segment", 4.0, 5.0},
        {{{"No", 5.1, 5.2}, {"todavía.", 5.2, 5.3}}, 5.1, 5.4, "unknown", nullptr, nullptr},
        {{{"No", 1, 1.2}, {"todavía.", 1.2, 1.8}}, 5.1, 5.4, "word", 1.0, 1.8},
        {{{"No", 1, 1.2}}, 3, 4, "unknown", nullptr, nullptr},
        {{{"No", 1, 1.2}}, nullptr, nullptr, "unknown", nullptr, nullptr},
    }));
    CAPTURE(caso.timing, caso.ini, caso.fin);

    const auto salida = asociar({segmento("No todavía.", caso.ps, caso.ini, caso.fin)}, {{0, 5, "A"}});

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["text"] == "No todavía.");
    CHECK(salida[0]["timing"] == caso.timing);
    CHECK(salida[0]["start"] == caso.esperado_ini);
    CHECK(salida[0]["end"] == caso.esperado_fin);
    if (std::string(caso.timing) == "unknown") {
        CHECK(salida[0]["speakers_detected"].is_null());
        CHECK(salida[0]["overlap"].is_null());
    }
    if (std::string(caso.timing) != "word") {
        CHECK(salida[0]["speaker"].is_null());
        CHECK(salida[0]["ambiguous"] == true);
    }
}

TEST_CASE("una fracción final de milisegundo no tiene intervalo representable") {
    const auto salida = asociar({segmento({{"sí", 10.0001, 10.0002}})}, {{0, 10, "A"}}, 10.00025);

    CHECK(salida[0]["timing"] == "unknown");
    CHECK(salida[0]["start"].is_null());
}

// ---------- D2: empates ----------
// Las etiquetas y el largo de los turnos están elegidos para que cada regla dé un resultado distinto al de las que
// le siguen.

TEST_CASE("en un empate gana el hablante de la palabra anterior") {
    const auto salida = asociar({segmento({{"Yo", 1.0, 1.5}, {"mando", 2.1, 2.5}, {"eso.", 3.0, 3.5}})},
                                {{0.0, 2.6, "SPEAKER_01"}, {2.0, 6.0, "SPEAKER_00"}}, 7.0);

    CHECK(resumen(salida) == Resumen{{"SPEAKER_01", "Yo mando"}, {"SPEAKER_00", "eso."}});
    // La primera abarca de 1,0 a 2,5 s, con medio segundo de los dos a la vez.
    CHECK(marcas(salida) == Marcas{{"SPEAKER_01", "sí", true}, {"SPEAKER_00", "no", false}});
}

TEST_CASE("la palabra anterior puede estar en el segmento de Whisper anterior") {
    const auto salida = asociar({segmento({{"Yo.", 1.0, 1.5}}), segmento({{"Mando.", 2.1, 2.5}})},
                                {{0.0, 2.6, "SPEAKER_01"}, {2.0, 6.0, "SPEAKER_00"}}, 7.0);

    CHECK(resumen(salida) == Resumen{{"SPEAKER_01", "Yo."}, {"SPEAKER_01", "Mando."}});
}

TEST_CASE("después de un segmento entero, la continuidad sigue a su hablante") {
    // El primer segmento no tiene palabras y lo cubre solo B. «Mando» empata entre A y B.
    const auto salida = asociar({segmento("mmm", {}, 0.5, 1.5), segmento({{"Mando.", 2.1, 2.5}})},
                                {{0.0, 2.6, "B"}, {2.0, 6.0, "A"}}, 7.0);

    CHECK(resumen(salida) == Resumen{{"B", "mmm"}, {"B", "Mando."}});
}

TEST_CASE("en un empate sin palabra anterior gana el turno más largo") {
    const auto salida =
        asociar({segmento({{"Mando.", 2.1, 2.5}})}, {{0.0, 6.0, "SPEAKER_01"}, {2.0, 3.0, "SPEAKER_00"}}, 7.0);

    CHECK(resumen(salida) == Resumen{{"SPEAKER_01", "Mando."}});
}

TEST_CASE("en un empate con turnos iguales gana la etiqueta menor") {
    const auto salida =
        asociar({segmento({{"Mando.", 2.1, 2.5}})}, {{2.0, 3.0, "SPEAKER_01"}, {2.0, 3.0, "SPEAKER_00"}}, 7.0);

    CHECK(resumen(salida) == Resumen{{"SPEAKER_00", "Mando."}});
}

// ---------- D3: palabras en huecos ----------

TEST_CASE("una palabra en un hueco va al turno más cercano si está a 0,25 s o menos") {
    const auto [ini, fin, voz] = GENERATE(table<double, double, const char*>({
        {2.10, 2.40, "SPEAKER_00"},  // a 0,10 s de SPEAKER_00 y a 0,60 s de SPEAKER_01
        {2.25, 2.50, "SPEAKER_00"},  // exactamente 0,25 s: entra
        {2.251, 2.50, "-"},          // 0,251 s de uno y 0,50 s del otro
        {2.60, 2.76, "SPEAKER_01"},  // a 0,24 s de SPEAKER_01
    }));
    CAPTURE(ini, fin);

    const auto salida =
        asociar({segmento({{"eh", ini, fin}})}, {{0.0, 2.0, "SPEAKER_00"}, {3.0, 5.0, "SPEAKER_01"}}, 6.0);

    CHECK(marcas(salida) == Marcas{{voz, "no", true}});
}

TEST_CASE("en un hueco a igual distancia sigue la continuidad") {
    // «y» está a 0,10 s de los dos; el turno de SPEAKER_01 es más largo.
    const auto salida = asociar({segmento({{"Bien", 1.0, 1.5}, {"y", 2.1, 2.3}})},
                                {{0.0, 2.0, "SPEAKER_00"}, {2.4, 5.0, "SPEAKER_01"}}, 6.0);

    CHECK(resumen(salida) == Resumen{{"SPEAKER_00", "Bien y"}});
}

TEST_CASE("en un hueco a igual distancia y sin palabra anterior gana el turno más largo") {
    const auto salida = asociar({segmento({{"y", 2.1, 2.3}})}, {{1.0, 2.0, "A"}, {2.4, 5.0, "B"}}, 6.0);

    CHECK(resumen(salida) == Resumen{{"B", "y"}});
}

// ---------- D5: marcas ----------

TEST_CASE("dos personas que hablan a la vez marcan superposición") {
    const auto salida = asociar({segmento({{"a", 0.5, 1.5}, {"b", 1.5, 2.5}, {"c", 2.5, 3.0}, {"d", 3.0, 4.5}})},
                                {{0.0, 5.0, "A"}, {2.0, 3.5, "B"}}, 6.0);

    REQUIRE(salida.size() == 1);
    CHECK(salida[0]["overlap"] == true);
    CHECK(salida[0]["text"] == "a b c d");
}

TEST_CASE("una interrupción breve también marca la intervención") {
    const std::vector<P> ps{{"p0", 0.5, 1.5},  {"p1", 1.5, 2.5},  {"p2", 2.5, 3.5},    {"p3", 3.5, 4.5},
                            {"p4", 4.5, 5.5},  {"p5", 5.5, 6.5},  {"p6", 6.5, 7.5},    {"p7", 7.5, 8.5},
                            {"p8", 8.5, 9.5},  {"p9", 9.5, 10.5}, {"p10", 10.5, 11.5}, {"p11", 11.5, 12.5}};

    const auto salida = asociar({segmento(ps)}, {{0.0, 13.0, "A"}, {5.0, 5.3, "B"}}, 14.0);

    CHECK(marcas(salida) == Marcas{{"A", "sí", true}});
}

TEST_CASE("los valores límite de las marcas") {
    struct Caso {
        const char* nombre;
        std::vector<P> ps;
        std::vector<T> turnos;
        Marcas esperado;
    };
    const auto caso = GENERATE(values<Caso>({
        {"roce de bordes: 0,15 s de superposición no alcanzan",
         {{"hola", 0.5, 2.5}}, {{0.0, 3.0, "A"}, {2.45, 4.0, "B"}}, {{"A", "no", false}}},
        {"0,200 s superpuestos marcan; 29,9 % ajeno y 50 % propio no vuelven ambigua",
         {{"palabra", 1.0, 2.0}}, {{1.0, 1.5, "A"}, {1.3, 1.599, "B"}}, {{"A", "sí", false}}},
        {"un segundo hablante con el 30 % vuelve ambigua",
         {{"palabra", 1.0, 2.0}}, {{1.0, 2.0, "A"}, {1.7, 2.0, "B"}}, {{"A", "sí", true}}},
        {"con menos de la mitad propia es ambigua",
         {{"palabra", 1.0, 2.0}}, {{1.0, 1.499, "A"}}, {{"A", "no", true}}},
        {"texto sin respaldo en la diarización",
         {{"uno", 1.0, 2.0}, {"dos", 2.0, 3.0}}, {{0.0, 1.8, "A"}}, {{"A", "no", true}}},
        {"sin hablante",
         {{"lejos", 3.0, 3.5}}, {{0.0, 1.0, "A"}}, {{"-", "no", true}}},
    }));
    CAPTURE(caso.nombre);

    const auto salida = asociar({segmento(caso.ps)}, caso.turnos);

    CHECK(marcas(salida) == caso.esperado);
}

TEST_CASE("la duda de una sola palabra pasa a toda la intervención") {
    // «no» empata entre A y B, y «firmo» entra por un hueco: la intervención entera queda ambigua.
    const auto empate = asociar({segmento({{"Yo", 0, 1}, {"no", 1, 1.1}, {"firmo.", 1.1, 2}})},
                                {{0, 2, "A"}, {1, 1.1, "B"}});
    CHECK(marcas(empate) == Marcas{{"A", "no", true}});

    const auto hueco = asociar({segmento({{"Yo", 0, 1}, {"no", 1, 1.1}, {"firmo.", 1.1, 2}})},
                               {{0, 1, "A"}, {1.1, 2, "A"}});
    CHECK(marcas(hueco) == Marcas{{"A", "no", true}});

    const auto cerca = asociar({segmento({{"No.", 1, 1.1}})}, {{0, 0.99, "A"}});
    CHECK(marcas(cerca) == Marcas{{"A", "no", true}});
    CHECK(cerca[0]["speakers_detected"] == json::array());
}

TEST_CASE("sin turnos, todo queda sin hablante y ambiguo") {
    const auto salida = asociar({segmento({{"Hola", 0.5, 1.0}, {"todos.", 1.0, 1.6}}),
                                 segmento({{"Arrancamos.", 2.0, 3.0}})},
                                {});

    CHECK(resumen(salida) == Resumen{{"-", "Hola todos."}, {"-", "Arrancamos."}});
    CHECK(marcas(salida) == Marcas{{"-", "no", true}, {"-", "no", true}});
}

TEST_CASE("no hay tope de hablantes") {
    const std::vector<const char*> voces{"S0", "S1", "S2", "S3", "S4", "S5", "S6", "S7"};
    std::vector<json> segmentos;
    std::vector<T> turnos;
    for (std::size_t k = 0; k < voces.size(); ++k) {
        const double base = 2.0 * static_cast<double>(k);
        turnos.push_back({1.0 + base, 2.5 + base, voces[k]});
        segmentos.push_back(segmento({{"Habla.", 1.2 + base, 2.2 + base}}));
    }

    const auto salida = asociar(segmentos, turnos, 20.0);

    REQUIRE(salida.size() == voces.size());
    for (std::size_t k = 0; k < voces.size(); ++k) CHECK(salida[k]["speaker"] == voces[k]);
}

TEST_CASE("cuenta cómo se decidió y qué hubo que recortar, como el meta de la app en Python") {
    const json asr = {{"language", "es"},
                      {"segments",
                       {segmento({{"uno", 0.5, 1.0}, {"dos", 1.8, 2.2}, {"tres", 3.1, 3.2}, {"cuatro", 4.5, 4.8}}),
                        segmento("mal", {{"otra", 0.2, 0.5}}, 0.2, 0.6), segmento("equis", {}, nullptr, nullptr),
                        segmento("fin fuera", {{"fin", 4.6, 5.4}, {"fuera", 5.1, 5.3}}, 4.6, 5.4),
                        segmento("ya", {}, 5.1, 5.2)}}};
    const json voces = json::parse(R"({"segments":[{"start":0.0,"end":2.0,"speaker":"A"},
                                                   {"start":2.0,"end":3.0,"speaker":"B"}]})");

    const auto salida = taqui::nucleo::asociar(asr, voces, 5.0);

    CHECK(salida.recortes_asr == json{{"segmentos_recortados", 1},
                                      {"intervalos_segmento_descartados", 1},
                                      {"palabras_recortadas", 1},
                                      {"palabras_descartadas", 1}});
    CHECK(salida.conteos == json{{"palabras", 4},
                                 {"palabras_por_empate", 1},
                                 {"palabras_por_hueco", 1},
                                 {"palabras_sin_hablante", 1},
                                 {"segmentos_respaldo", 4},
                                 {"segmentos_sin_tiempo", 2},
                                 {"intervenciones", 7},
                                 {"intervenciones_sin_hablante", 4},
                                 {"intervenciones_sin_tiempo", 2},
                                 {"intervenciones_overlap", 0},
                                 {"intervenciones_ambiguous", 6}});
}

TEST_CASE("redondea los empates a tres decimales como Python") {
    // Los dos extremos son exactos en binario y caen justo en la mitad: gana el milisegundo par.
    const auto salida = asociar({segmento({{"ya", 0.0625, 0.1875}})}, {{0.0, 1.0, "A"}});

    CHECK(salida[0]["start"] == 0.062);
    CHECK(salida[0]["end"] == 0.188);
}
