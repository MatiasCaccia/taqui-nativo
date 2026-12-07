// Lo que necesita la pantalla de nombres: lo ya guardado, guardar con el fragmento que se escuchó y las ayudas al
// escribir, como en src/asociacion/etiquetado.py.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <map>
#include <string>
#include <vector>

#include "flujo/identificacion.h"
#include "flujo/reuniones.h"
#include "nucleo/nombres.h"
#include "unidad/banco.h"

using banco::Banco;
using Catch::Matchers::ContainsSubstring;
using taqui::flujo::ErrorFlujo;
using taqui::nucleo::sugerencias;
using Escritos = std::map<std::string, std::string>;

TEST_CASE("Se sugieren los nombres de las otras voces que empiezan como lo escrito") {
    const std::vector<std::string> orden{"A", "B", "C", "D"};
    const Escritos escritos{{"A", "  Ana  María "}, {"B", "ana maría"}, {"C", "Berto"}, {"D", "an"}};
    CHECK(sugerencias(orden, escritos, "D") == std::vector<std::string>{"Ana María"});
    CHECK(sugerencias(orden, {{"A", "Ana"}, {"C", "Berto"}}, "B") == std::vector<std::string>{"Ana", "Berto"});
    CHECK(sugerencias(orden, {{"A", "Ana"}}, "A").empty());
    CHECK(sugerencias(orden, {{"A", "ÁNGEL"}, {"B", "áng"}}, "B") == std::vector<std::string>{"ÁNGEL"});
}

TEST_CASE("Lo guardado se retoma, con el fragmento que se había escuchado") {
    Banco b("nombrado");
    banco::exigir_ffmpeg(b);
    banco::correr(b);

    auto leida = taqui::flujo::leer_identificacion(b.reunion);
    REQUIRE(leida.voces.size() == 2);
    CHECK_FALSE(leida.guardada);
    CHECK(leida.nombres.empty());
    CHECK(leida.fragmento.at("SPEAKER_00") == 1);

    taqui::flujo::nombrar_voces(b.reunion, Escritos{{"SPEAKER_00", " Ana "}});
    leida = taqui::flujo::leer_identificacion(b.reunion);
    CHECK(leida.guardada);
    CHECK(leida.nombres == Escritos{{"SPEAKER_00", "Ana"}});
    CHECK_THAT(banco::leer(b.reunion / "transcription.json"), ContainsSubstring("\"Ana\""));
    const auto estado = nlohmann::json::parse(banco::leer(b.reunion / "workflow.json"));
    CHECK(estado.at("estado") == "completado");
    const auto reuniones = taqui::flujo::listar_reuniones(b.raiz);
    REQUIRE(reuniones.size() == 1);
    CHECK(reuniones.front().nombrable);

    taqui::flujo::nombrar_voces(b.reunion, std::nullopt);
    CHECK_FALSE(taqui::flujo::leer_identificacion(b.reunion).guardada);
}

TEST_CASE("En una reunión de la app en Python no se ponen nombres") {
    Banco b("nombrado-python");
    banco::exigir_ffmpeg(b);
    banco::correr(b);
    banco::escribir(b.reunion / "workflow.json", R"({"version":1,"estado":"completado"})");
    CHECK_THROWS_WITH(taqui::flujo::nombrar_voces(b.reunion, Escritos{{"SPEAKER_00", "Ana"}}),
                      ContainsSubstring("app en Python"));
    CHECK_FALSE(taqui::flujo::listar_reuniones(b.raiz).front().nombrable);
}
