// Escuchar las voces de una reunión y guardar los nombres.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "audio/wav.h"
#include "flujo/etapas.h"
#include "flujo/identificacion.h"
#include "flujo/publicar.h"

namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
using taqui::flujo::ErrorFlujo;

namespace {

struct Temporal {
    fs::path ruta;
    explicit Temporal(const char* nombre) : ruta(fs::temp_directory_path() / ("taqui-voces-" + std::string(nombre))) {
        fs::remove_all(ruta);
        fs::create_directories(ruta);
    }
    ~Temporal() { fs::remove_all(ruta); }
};

void escribir(const fs::path& ruta, const std::string& contenido) { std::ofstream(ruta, std::ios::binary) << contenido; }

std::string leer(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
}

std::string numero(std::uint32_t valor, int bytes) {
    std::string salida;
    for (int i = 0; i < bytes; ++i) salida += static_cast<char>((valor >> (8 * i)) & 0xFF);
    return salida;
}

std::string wav(const std::string& datos) {
    return "RIFF" + numero(static_cast<std::uint32_t>(36 + datos.size()), 4) + "WAVEfmt " + numero(16, 4) + numero(1, 2) +
           numero(1, 2) + numero(16000, 4) + numero(32000, 4) + numero(2, 2) + numero(16, 2) + "data" +
           numero(static_cast<std::uint32_t>(datos.size()), 4) + datos;
}

std::string muestras(int desde, int n) {
    std::string salida;
    for (int i = desde; i < desde + n; ++i) salida += numero(static_cast<std::uint32_t>(i), 2);
    return salida;
}

/// Una reunión de 10 s: SPEAKER_00 habla de 0,5 a 3 y de 6,5 a 9; SPEAKER_01, de 3,5 a 6.
void crear_reunion(const fs::path& carpeta) {
    fs::create_directories(carpeta);
    escribir(carpeta / "audio.wav", wav(muestras(0, 160000)));
    escribir(carpeta / "diarization.json", R"({"segments":[
        {"start":0.5,"end":3.0,"speaker":"SPEAKER_00"},{"start":3.5,"end":6.0,"speaker":"SPEAKER_01"},
        {"start":6.5,"end":9.0,"speaker":"SPEAKER_00"}]})");
    escribir(carpeta / "asr.json", R"({"language":"es","segments":[
        {"start":0.6,"end":1.4,"text":"Arrancamos ya.","words":[{"word":"Arrancamos","start":0.6,"end":1.2},{"word":"ya.","start":1.2,"end":1.4}]},
        {"start":3.6,"end":4.5,"text":"De acuerdo.","words":[{"word":"De","start":3.6,"end":3.8},{"word":"acuerdo.","start":3.8,"end":4.5}]}]})");
}

json leer_json(const fs::path& ruta) { return json::parse(leer(ruta)); }

std::map<std::string, std::string> foto(const fs::path& carpeta) {
    std::map<std::string, std::string> salida;
    for (const auto& item : fs::recursive_directory_iterator(carpeta))
        salida[item.path().filename().string()] = item.is_regular_file() ? leer(item.path()) : "<carpeta>";
    return salida;
}

}  // namespace

TEST_CASE("escribe fuera de la reunión un WAV por voz con las muestras de su fragmento") {
    const Temporal t("escuchar");
    crear_reunion(t.ruta / "reunion");
    const auto antes = foto(t.ruta / "reunion");

    const auto escritos = taqui::flujo::escribir_fragmentos(t.ruta / "reunion", t.ruta / "escuchar");

    REQUIRE(escritos.size() == 2);
    CHECK(escritos[0].voz.etiqueta == "SPEAKER_00");
    CHECK(escritos[0].numero == 1);
    // Sus dos tramos solos duran 2,5 s: sin candidatos, el primero de los más largos.
    CHECK(leer(escritos[0].archivo) == wav(muestras(8000, 40000)));
    CHECK(leer(t.ruta / "escuchar" / "SPEAKER_01.wav") == wav(muestras(56000, 40000)));
    CHECK(taqui::flujo::escribir_fragmentos(t.ruta / "reunion", t.ruta / "escuchar", 5)[0].numero == 1);
    CHECK(foto(t.ruta / "reunion") == antes);
    CHECK_THROWS_AS(taqui::flujo::escribir_fragmentos(t.ruta / "reunion", t.ruta / "reunion" / "x"), ErrorFlujo);
    CHECK_THROWS_AS(taqui::flujo::escribir_fragmentos(t.ruta / "reunion", t.ruta / "reunion"), ErrorFlujo);
    CHECK(foto(t.ruta / "reunion") == antes);
}

TEST_CASE("guardar los nombres publica la transcripción, su meta y speakers.json sin cambiar texto ni tiempos") {
    const Temporal t("guardar");
    const fs::path reunion = t.ruta / "reunion";
    crear_reunion(reunion);
    taqui::flujo::guardar_nombres(reunion, std::nullopt);
    const json sin = leer_json(reunion / "transcription.json");
    CHECK_FALSE(fs::exists(reunion / "speakers.json"));
    CHECK(leer_json(reunion / "transcription.meta.json")["etiquetado"] == false);

    taqui::flujo::guardar_nombres(reunion, std::map<std::string, std::string>{{"SPEAKER_00", "  Lidia  "}});

    json esperado = sin;
    for (auto& fila : esperado["segments"]) {
        if (fila["speaker"] == "SPEAKER_00") fila["name"] = "Lidia";
        for (auto& d : fila["speakers_detected"])
            if (d["speaker"] == "SPEAKER_00") d["name"] = "Lidia";
    }
    CHECK(leer_json(reunion / "transcription.json") == esperado);
    CHECK(leer_json(reunion / "speakers.json") == json::parse(R"({
        "SPEAKER_00":{"name":"Lidia","clip_start":0.5,"clip_end":3.0},
        "SPEAKER_01":{"name":null,"clip_start":3.5,"clip_end":6.0}})"));
    const json meta = leer_json(reunion / "transcription.meta.json");
    CHECK(meta["etiquetado"] == true);
    CHECK(meta["duracion_audio_s"] == 10.0);
    CHECK(meta["sha256"]["transcription.json"] == taqui::audio::sha256_de(reunion / "transcription.json"));
    CHECK(meta["sha256"]["speakers.json"] == taqui::audio::sha256_de(reunion / "speakers.json"));
    CHECK(meta["sha256"]["audio.wav"] == taqui::audio::sha256_de(reunion / "audio.wav"));
    CHECK(meta["semilla_fragmentos"] ==
          std::stoull(taqui::audio::sha256_de(reunion / "diarization.json").substr(0, 16), nullptr, 16));
    CHECK(meta["umbrales"]["hueco_max_s"] == 0.25);
    CHECK(meta["conteos"]["intervenciones"] == 2);

    taqui::flujo::guardar_nombres(reunion, std::nullopt);
    CHECK_FALSE(fs::exists(reunion / "speakers.json"));
    CHECK(leer_json(reunion / "transcription.json") == sin);
}

TEST_CASE("rechaza nombres para voces que no están y reuniones incompletas, sin escribir nada") {
    const Temporal t("rechazo");
    const fs::path reunion = t.ruta / "reunion";
    crear_reunion(reunion);
    const auto antes = foto(reunion);

    CHECK_THROWS_AS(taqui::flujo::guardar_nombres(reunion, std::map<std::string, std::string>{{"SPEAKER_07", "Ana"}}),
                    ErrorFlujo);
    CHECK(foto(reunion) == antes);
    fs::remove(reunion / "asr.json");
    CHECK_THROWS_AS(taqui::flujo::guardar_nombres(reunion, std::nullopt), ErrorFlujo);
}

TEST_CASE("si la publicación falla a mitad de camino, queda lo anterior byte a byte") {
    const Temporal t("revertir");
    escribir(t.ruta / "a.json", "viejo a");
    escribir(t.ruta / "viejo.json", "para borrar");
    fs::create_directories(t.ruta / "c.json" / "ocupado");  // no se puede reemplazar una carpeta con contenido
    const auto antes = foto(t.ruta);

    CHECK_THROWS_AS(taqui::flujo::escribir_juntos(t.ruta, {{"a.json", "nuevo a"}, {"b.json", "nuevo b"},
                                                           {"c.json", "nuevo c"}}, {"viejo.json"}),
                    ErrorFlujo);
    CHECK(foto(t.ruta) == antes);

    taqui::flujo::escribir_juntos(t.ruta, {{"a.json", "nuevo a"}}, {"viejo.json", "no-estaba.json"});
    CHECK(leer(t.ruta / "a.json") == "nuevo a");
    CHECK_FALSE(fs::exists(t.ruta / "viejo.json"));
    CHECK(foto(t.ruta).size() == 3);  // a.json, c.json y ocupado: sin temporales ni respaldos
}

TEST_CASE("fragmentos y nombres se pueden pedir por argumentos") {
    const Temporal t("etapa");
    crear_reunion(t.ruta / "reunion");
    const std::string reunion = (t.ruta / "reunion").string(), salida_ = (t.ruta / "escuchar").string();
    std::ostringstream salida, errores;
    const auto correr = [&](const std::vector<std::string>& a) { return taqui::flujo::correr_etapa(a, salida, errores); };

    CHECK(correr({"fragmentos", "--reunion", reunion}) == 2);
    CHECK(correr({"nombres", "--reunion", reunion}) == 2);
    CHECK(correr({"nombres", "--reunion", reunion, "--sin-nombres", "SPEAKER_00=Ana"}) == 2);
    CHECK(correr({"fragmentos", "--reunion", reunion, "--salida", salida_, "--cual", "cero"}) == 2);
    CHECK(correr({"fragmentos", "--reunion", reunion, "--salida", salida_}) == 0);
    CHECK_THAT(salida.str(), ContainsSubstring("SPEAKER_00") && ContainsSubstring("Arrancamos ya."));
    CHECK(correr({"nombres", "--reunion", reunion, "SPEAKER_00=Ana María", "SPEAKER_01=Berto"}) == 0);
    CHECK(leer_json(t.ruta / "reunion" / "speakers.json")["SPEAKER_00"]["name"] == "Ana María");
    CHECK(correr({"nombres", "--reunion", reunion, "SPEAKER_09=Ana"}) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("SPEAKER_09"));
}
