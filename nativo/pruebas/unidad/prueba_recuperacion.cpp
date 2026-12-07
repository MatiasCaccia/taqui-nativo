// Las grabaciones que se interrumpieron: cuáles se ofrecen, recuperarlas y dejar de avisar, como src/captura/recuperacion.py.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>

#include "audio/huella.h"
#include "audio/wav.h"
#include "banco.h"
#include "flujo/grabacion.h"
#include "flujo/recuperacion.h"
#include "flujo/reuniones.h"

using namespace banco;
using Catch::Matchers::ContainsSubstring;
using taqui::flujo::consultar_interrumpidas;

namespace {

constexpr const char* informe = R"json({"archivo":"charla.wav","inicio":"2026-12-05T10:00:00",
    "estado":"grabando (si queda así, la grabación se interrumpió)","consentimiento":{"aviso_confirmado":true}})json";

/// Una carpeta de grabaciones con una que quedó a medias.
fs::path interrumpida(const Banco& b) {
    const fs::path carpeta = b.raiz / "grabaciones";
    fs::create_directories(carpeta);
    escribir(carpeta / "charla.wav", wav(7));
    escribir(carpeta / "charla.json", informe);
    return carpeta;
}

}  // namespace

TEST_CASE("Se ofrece la grabación que quedó a medias, con su fecha y su duración", "[recuperacion]") {
    Banco b("interrumpida");
    const fs::path carpeta = interrumpida(b);
    escribir(carpeta / "entera.wav", wav(2));
    escribir(carpeta / "entera.json", R"({"archivo":"entera.wav","estado":"completa"})");
    const auto hay = consultar_interrumpidas(carpeta);
    REQUIRE(hay.size() == 1);
    CHECK(hay[0].wav.filename() == "charla.wav");
    CHECK(hay[0].inicio == "2026-12-05T10:00:00");
    CHECK(hay[0].duracion_s == 10.0);
    CHECK(consultar_interrumpidas(b.raiz / "no-existe").empty());
}

TEST_CASE("No se ofrece lo que no pasa las verificaciones", "[recuperacion]") {
    Banco b("no-verifica");
    const fs::path carpeta = interrumpida(b);
    SECTION("el WAV no se lee") { escribir(carpeta / "charla.wav", "esto no es audio"); }
    SECTION("falta el WAV") { fs::remove(carpeta / "charla.wav"); }
    SECTION("el reporte nombra otro archivo") {
        escribir(carpeta / "otra.wav", wav(3));
        escribir(carpeta / "charla.json", R"({"archivo":"otra.wav","estado":"grabando"})");
    }
    SECTION("el reporte nombra una ruta") {
        escribir(carpeta / "charla.json", R"({"archivo":"../grabaciones/charla.wav","estado":"grabando"})");
    }
    SECTION("el reporte está roto") { escribir(carpeta / "charla.json", "{"); }
#ifndef _WIN32
    SECTION("el WAV es un enlace") {
        fs::rename(carpeta / "charla.wav", b.raiz / "afuera.wav");
        fs::create_symlink(b.raiz / "afuera.wav", carpeta / "charla.wav");
    }
#endif
    CHECK(consultar_interrumpidas(carpeta).empty());
}

#ifndef _WIN32
TEST_CASE("Lo que se está grabando ahora no se ofrece", "[recuperacion]") {
    Banco b("en-curso");
    const fs::path carpeta = b.raiz / "grabaciones";
    fs::create_directories(carpeta);
    auto escritor = std::make_unique<taqui::audio::EscritorWav>(carpeta / "charla.wav");
    escritor->escribir(std::vector<float>(16000, 0.1F));
    escribir(carpeta / "charla.json", informe);
    CHECK(consultar_interrumpidas(carpeta).empty());
    escritor.reset();
    CHECK(consultar_interrumpidas(carpeta).size() == 1);
}
#endif

TEST_CASE("Con «no avisar más» deja de ofrecerse sin borrar nada, hasta que cambie", "[recuperacion]") {
    Banco b("omitida");
    const fs::path carpeta = interrumpida(b);
    taqui::flujo::no_avisar_mas(consultar_interrumpidas(carpeta).at(0));
    CHECK(consultar_interrumpidas(carpeta).empty());
    CHECK(leer(carpeta / "charla.wav") == wav(7));
    CHECK(leer(carpeta / "charla.json") == informe);
    const json marca = json::parse(leer(carpeta / ".charla.wav.recuperada.json"));
    CHECK(marca.at("version") == 2);
    CHECK(marca.at("decision") == "omitida");
    CHECK(marca.at("sha256_audio") == taqui::audio::sha256_de(carpeta / "charla.wav"));
    escribir(carpeta / "charla.wav", wav(8));
    CHECK(consultar_interrumpidas(carpeta).size() == 1);
}

TEST_CASE("La marca de la primera versión de la app en Python cuenta como aceptada", "[recuperacion]") {
    Banco b("marca-vieja");
    const fs::path carpeta = interrumpida(b);
    const json marca = {{"version", 1},
                        {"sha256_audio", taqui::audio::sha256_de(carpeta / "charla.wav")},
                        {"sha256_reporte", taqui::audio::sha256_de(carpeta / "charla.json")}};
    escribir(carpeta / ".charla.wav.recuperada.json", marca.dump());
    CHECK(consultar_interrumpidas(carpeta).empty());
}

TEST_CASE("Recuperar deja la reunión en la lista, anota la grabación como propia y no toca el original", "[recuperacion]") {
    Banco b("recuperada");
    exigir_ffmpeg(b);
    const fs::path carpeta = interrumpida(b);
    taqui::flujo::recuperar(consultar_interrumpidas(carpeta).at(0), b.reunion, b.raiz / "registro.jsonl");
    const auto reuniones = taqui::flujo::listar_reuniones(b.raiz);
    REQUIRE(reuniones.size() == 1);
    CHECK(reuniones[0].estado == taqui::flujo::Estado::sin_transcripcion);
    CHECK(leer(b.reunion / "captura.json") == informe);
    CHECK_THAT(leer(b.raiz / "registro.jsonl"), ContainsSubstring(taqui::audio::sha256_de(carpeta / "charla.wav")));
    CHECK(leer(carpeta / "charla.wav") == wav(7));
    CHECK(leer(carpeta / "charla.json") == informe);
    CHECK(json::parse(leer(carpeta / ".charla.wav.recuperada.json")).at("decision") == "aceptada");
    CHECK(consultar_interrumpidas(carpeta).empty());
    const auto avisos = taqui::flujo::avisos_de_captura(b.reunion);
    REQUIRE(avisos.size() == 1);
    CHECK_THAT(avisos[0], ContainsSubstring("se interrumpió"));
}

TEST_CASE("Si la grabación cambió desde que se ofreció, no se recupera", "[recuperacion]") {
    Banco b("cambiada");
    const fs::path carpeta = interrumpida(b);
    const auto ofrecida = consultar_interrumpidas(carpeta).at(0);
    escribir(carpeta / "charla.wav", wav(9));
    CHECK_THROWS_WITH(taqui::flujo::recuperar(ofrecida, b.reunion, b.raiz / "registro.jsonl"), ContainsSubstring("cambiaron"));
    CHECK_FALSE(fs::exists(b.reunion));
    CHECK_FALSE(fs::exists(b.raiz / "registro.jsonl"));
}
