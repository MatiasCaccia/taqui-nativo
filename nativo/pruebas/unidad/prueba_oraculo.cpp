// El comparador contra las transcripciones congeladas, usado como desde la línea de comandos sobre muestras inventadas.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "oraculo/oraculo.h"

namespace fs = std::filesystem;
namespace oraculo = taqui::oraculo;
using nlohmann::json;
using Catch::Matchers::ContainsSubstring;

namespace {

const json transcripcion_a = json::parse(R"({"segments":[{"start":0.0,"end":1.5,"speaker":"SPEAKER_00","text":"hola"}]})");

/// Una muestra chica en una carpeta temporal, con la misma forma que la del repo.
struct Muestra {
    fs::path raiz;
    json elementos = json::array();

    Muestra() : raiz(fs::temp_directory_path() / ("taqui-oraculo-" + std::to_string(std::random_device{}()))) {
        fs::create_directories(raiz / "salidas");
        escribir_manifiesto();
        anotar({});
    }
    ~Muestra() { fs::remove_all(raiz); }
    Muestra(const Muestra&) = delete;
    Muestra& operator=(const Muestra&) = delete;

    static void escribir(const fs::path& ruta, const std::string& texto) {
        std::ofstream(ruta, std::ios::binary) << texto;
    }
    void escribir_manifiesto() const {
        escribir(raiz / "manifiesto.json", json{{"contenido", {{"elementos", elementos}}}}.dump());
    }
    void agregar(const std::string& id, const json& congelada, long cuadros = 32000,
                 const std::string& fuente = "figshare") {
        elementos.push_back({{"id", id}, {"fuente", fuente}, {"modulos", {"asociacion"}}, {"cuadros", cuadros}});
        escribir_manifiesto();
        const auto carpeta = raiz / "salidas" / id;
        fs::create_directories(carpeta);
        escribir(carpeta / "asr.json", json{{"origen", id}}.dump());
        escribir(carpeta / "diarization.json", json{{"voces", id}}.dump());
        escribir(carpeta / "transcription.json", congelada.dump());
    }
    void anotar(const std::vector<std::string>& ids) const {
        std::string texto = "# idénticas\n";
        for (const auto& id : ids) texto += id + "\n";
        escribir(raiz / "identicas.txt", texto);
    }
    std::vector<std::string> argumentos(int esperados) const {
        return {"--manifiesto", (raiz / "manifiesto.json").string(), "--salidas", (raiz / "salidas").string(),
                "--identicas",  (raiz / "identicas.txt").string(),   "--esperados", std::to_string(esperados)};
    }
};

struct Corrida {
    int codigo;
    std::string texto;
};

Corrida correr(const std::vector<std::string>& argumentos, const oraculo::Generador& generar) {
    std::ostringstream salida;
    const int codigo = oraculo::ejecutar(argumentos, generar, salida);
    return {codigo, salida.str()};
}

oraculo::Generador siempre(const json& resultado) {
    return [resultado](const json&, const json&, double) { return resultado; };
}

}  // namespace

TEST_CASE("una transcripción igual a la congelada cuenta como idéntica") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);

    const auto corrida = correr(muestra.argumentos(1), siempre(transcripcion_a));

    CHECK(corrida.codigo == oraculo::bien);
    CHECK_THAT(corrida.texto, ContainsSubstring("idénticas: 1 de 1"));
}

TEST_CASE("una transcripción distinta no cuenta y se informa dónde difiere") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    auto distinta = transcripcion_a;
    distinta["segments"][0]["text"] = "chau";

    const auto corrida = correr(muestra.argumentos(1), siempre(distinta));

    CHECK(corrida.codigo == oraculo::bien);
    CHECK_THAT(corrida.texto, ContainsSubstring("idénticas: 0 de 1"));
    CHECK_THAT(corrida.texto, ContainsSubstring("a: difiere en /segments/0/text"));
}

TEST_CASE("el mismo número escrito como entero o con decimales es el mismo segmento") {
    Muestra muestra;
    muestra.agregar("a", json::parse(R"({"segments":[{"start":5.0}]})"));

    const auto corrida = correr(muestra.argumentos(1), siempre(json::parse(R"({"segments":[{"start":5}]})")));

    CHECK_THAT(corrida.texto, ContainsSubstring("idénticas: 1 de 1"));
}

TEST_CASE("el generador recibe el texto, las voces y la duración del audio de cada elemento") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a, 40000);
    json asr, voces;
    double duracion = 0;

    correr(muestra.argumentos(1), [&](const json& a, const json& d, double s) {
        asr = a;
        voces = d;
        duracion = s;
        return transcripcion_a;
    });

    CHECK(asr == json::parse(R"({"origen":"a"})"));
    CHECK(voces == json::parse(R"({"voces":"a"})"));
    CHECK(duracion == 2.5);
}

TEST_CASE("solo se comparan los elementos de Figshare, que son los de la asociación") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    muestra.agregar("clip-x", transcripcion_a, 32000, "clip");

    const auto corrida = correr(muestra.argumentos(1), siempre(transcripcion_a));

    CHECK(corrida.codigo == oraculo::bien);
    CHECK_THAT(corrida.texto, ContainsSubstring("idénticas: 1 de 1"));
}

TEST_CASE("si la generación falla, ese elemento no cuenta y se informa el motivo") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);

    const auto corrida = correr(muestra.argumentos(1), [](const json&, const json&, double) -> json {
        throw std::runtime_error("sin implementar");
    });

    CHECK(corrida.codigo == oraculo::bien);
    CHECK_THAT(corrida.texto, ContainsSubstring("idénticas: 0 de 1"));
    CHECK_THAT(corrida.texto, ContainsSubstring("a: sin implementar"));
}

TEST_CASE("falla si algo anotado como idéntico deja de serlo") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    muestra.agregar("b", transcripcion_a);
    muestra.anotar({"a"});

    const auto corrida = correr(muestra.argumentos(2), [](const json& asr, const json&, double) {
        // «b» sale bien y «a» no: el total no baja, pero hay un retroceso.
        return asr.at("origen") == "b" ? transcripcion_a : json::object();
    });

    CHECK(corrida.codigo == oraculo::retroceso);
    CHECK_THAT(corrida.texto, ContainsSubstring("dejó de ser idéntica: a"));
}

TEST_CASE("avisa cuáles son idénticas y todavía no están anotadas") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);

    const auto corrida = correr(muestra.argumentos(1), siempre(transcripcion_a));

    CHECK(corrida.codigo == oraculo::bien);
    CHECK_THAT(corrida.texto, ContainsSubstring("sin anotar: a"));
}

TEST_CASE("no da resultado si la muestra no tiene la cantidad esperada") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);

    const auto corrida = correr(muestra.argumentos(74), siempre(transcripcion_a));

    CHECK(corrida.codigo == oraculo::error_arnes);
    CHECK_THAT(corrida.texto, ContainsSubstring("se esperaban 74 elementos y hay 1"));
}

TEST_CASE("no da resultado si falta una transcripción congelada") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    fs::remove(muestra.raiz / "salidas" / "a" / "transcription.json");

    const auto corrida = correr(muestra.argumentos(1), siempre(transcripcion_a));

    CHECK(corrida.codigo == oraculo::error_arnes);
    CHECK_THAT(corrida.texto, ContainsSubstring("transcription.json"));
}

TEST_CASE("no da resultado si hay anotado un elemento que no está en la muestra") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    muestra.anotar({"fantasma"});

    const auto corrida = correr(muestra.argumentos(1), siempre(transcripcion_a));

    CHECK(corrida.codigo == oraculo::error_arnes);
    CHECK_THAT(corrida.texto, ContainsSubstring("fantasma"));
}

TEST_CASE("no da resultado si falta un argumento o hay uno desconocido") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    auto incompletos = muestra.argumentos(1);
    incompletos.resize(4);
    auto desconocidos = muestra.argumentos(1);
    desconocidos.push_back("--otro");

    CHECK(correr(incompletos, siempre(transcripcion_a)).codigo == oraculo::error_arnes);
    CHECK(correr(desconocidos, siempre(transcripcion_a)).codigo == oraculo::error_arnes);
}

TEST_CASE("el modo control exige que todas salgan idénticas usando las congeladas") {
    Muestra muestra;
    muestra.agregar("a", transcripcion_a);
    auto argumentos = muestra.argumentos(1);
    argumentos.push_back("--control");

    const auto corrida = correr(argumentos, [](const json&, const json&, double) -> json {
        throw std::runtime_error("en control no se llama al generador");
    });

    CHECK(corrida.codigo == oraculo::bien);
    CHECK_THAT(corrida.texto, ContainsSubstring("control: idénticas: 1 de 1"));
}
