// Importar audio. Los casos de rechazo salen de tests/diarizacion/test_entrada.py; el resto, de src/ingesta/audio.py.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "audio/ingesta.h"
#include "audio/wav.h"
#include "flujo/etapas.h"

namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::MessageMatches;
using taqui::audio::ErrorAudio;

namespace {

struct Temporal {
    fs::path ruta;
    explicit Temporal(const char* nombre) : ruta(fs::temp_directory_path() / ("taqui-ingesta-" + std::string(nombre))) {
        fs::remove_all(ruta);
        fs::create_directories(ruta);
        ruta = fs::canonical(ruta);
    }
    ~Temporal() { fs::remove_all(ruta); }
};

void escribir(const fs::path& ruta, const std::string& contenido) {
    std::ofstream(ruta, std::ios::binary) << contenido;
}

std::string leer(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
}

std::string numero(std::uint32_t valor, int bytes) {
    std::string salida;
    for (int i = 0; i < bytes; ++i) salida += static_cast<char>((valor >> (8 * i)) & 0xFF);
    return salida;
}

/// Un WAV PCM armado byte a byte, con los datos que se le pasen.
std::string wav(const std::string& datos, std::uint32_t hz = 16000, std::uint32_t canales = 1, std::uint32_t ancho = 2) {
    return "RIFF" + numero(static_cast<std::uint32_t>(36 + datos.size()), 4) + "WAVEfmt " + numero(16, 4) + numero(1, 2) +
           numero(canales, 2) + numero(hz, 4) + numero(hz * canales * ancho, 4) + numero(canales * ancho, 2) +
           numero(ancho * 8, 2) + "data" + numero(static_cast<std::uint32_t>(datos.size()), 4) + datos;
}

/// `n` muestras mono de 16 bits distintas entre sí.
std::string muestras(int n, int desde = 0) {
    std::string salida;
    for (int i = 0; i < n; ++i) salida += numero(static_cast<std::uint32_t>(desde + i * 7), 2);
    return salida;
}

/// Importa; en Windows se saltea la prueba si la máquina no tiene FFmpeg.
nlohmann::ordered_json importar(const std::vector<fs::path>& fuentes, const fs::path& reunion) {
    try {
        return taqui::audio::ingestar(fuentes, reunion);
    } catch (const ErrorAudio& error) {
#ifdef _WIN32
        if (std::string(error.what()).find("FFmpeg no está instalado") != std::string::npos) SKIP("sin FFmpeg");
#endif
        throw;
    }
}

}  // namespace

TEST_CASE("calcula el SHA-256 de un archivo") {
    const Temporal t("huella");
    escribir(t.ruta / "abc", "abc");

    CHECK(taqui::audio::sha256_de(t.ruta / "abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_THROWS_AS(taqui::audio::sha256_de(t.ruta / "falta"), ErrorAudio);
}

TEST_CASE("acepta un WAV de 16 kHz, mono y PCM16, y cuenta sus muestras sin tocarlo") {
    const Temporal t("valido");
    const std::string contenido = wav(muestras(40000));
    escribir(t.ruta / "ok.wav", contenido);

    CHECK(taqui::audio::verificar_wav(t.ruta / "ok.wav") == 40000);
    CHECK(leer(t.ruta / "ok.wav") == contenido);
}

TEST_CASE("rechaza un WAV que no sea de 16 kHz, mono y PCM16, y dice por qué") {
    const Temporal t("rechazos");
    const auto error = [&](const std::string& contenido, const std::string& dice) {
        escribir(t.ruta / "malo.wav", contenido);
        CHECK_THROWS_MATCHES(taqui::audio::verificar_wav(t.ruta / "malo.wav"), ErrorAudio,
                             MessageMatches(ContainsSubstring("malo.wav") && ContainsSubstring(dice)));
    };
    error(wav(muestras(100), 16000, 2), "2 canales");
    error(wav(muestras(100), 48000), "48000 Hz");
    error(wav(std::string(300, '\0'), 16000, 1, 3), "24 bits");
    error("esto no es audio", "no es un WAV PCM16 legible");
    error(wav(""), "no tiene muestras");
    error(wav(muestras(100)).substr(0, 144), "truncado");
    CHECK_THROWS_MATCHES(taqui::audio::verificar_wav(t.ruta / "falta.wav"), ErrorAudio,
                         MessageMatches(ContainsSubstring("falta.wav")));
}

TEST_CASE("une las fuentes en orden en un audio.wav, las copia y anota el manifiesto") {
    const Temporal t("une");
    const std::string uno = muestras(1600), dos = muestras(800, 5000);
    escribir(t.ruta / "parte uno.wav", wav(uno));
    escribir(t.ruta / u8"dos ñ.wav", wav(dos));
    const fs::path reunion = t.ruta / "reunion";

    const auto manifiesto = importar({t.ruta / "parte uno.wav", t.ruta / u8"dos ñ.wav"}, reunion);

    // Un WAV de 16 kHz, mono y PCM16 sale de FFmpeg con las mismas muestras: el resultado se conoce de antemano.
    CHECK(leer(reunion / "audio.wav") == wav(uno + dos));
    CHECK(leer(reunion / "fuentes" / "001-parte uno.wav") == wav(uno));
    CHECK(leer(t.ruta / "parte uno.wav") == wav(uno));
    CHECK(manifiesto["muestras"] == 2400);
    CHECK(manifiesto["duracion_s"] == 0.15);
    CHECK(manifiesto["sha256_audio"] == taqui::audio::sha256_de(reunion / "audio.wav"));
    const auto& segunda = manifiesto["fuentes"][1];
    CHECK(segunda["orden"] == 2);
    CHECK(segunda["fuente"] == "fuentes/002-dos ñ.wav");
    CHECK(segunda["nombre_original"] == "dos ñ.wav");
    CHECK(segunda["inicio_muestra"] == 1600);
    CHECK(segunda["fin_muestra"] == 2400);
    CHECK(segunda["inicio_s"] == 0.1);
    CHECK(segunda["sha256_fuente"] == taqui::audio::sha256_de(t.ruta / u8"dos ñ.wav"));
    CHECK(nlohmann::json::parse(leer(reunion / "ingesta.json")) == nlohmann::json(manifiesto));
    CHECK(taqui::audio::validar_ingesta(reunion) == nlohmann::json(manifiesto));
}

TEST_CASE("convierte con FFmpeg lo que no está en el formato pedido") {
    const Temporal t("convierte");
    escribir(t.ruta / "estereo.wav", wav(std::string(4800 * 4, '\0'), 48000, 2));

    const auto manifiesto = importar({t.ruta / "estereo.wav"}, t.ruta / "reunion");

    CHECK(manifiesto["muestras"] == 1600);
    CHECK(taqui::audio::verificar_wav(t.ruta / "reunion" / "audio.wav") == 1600);
}

TEST_CASE("un archivo que no es audio se rechaza y no queda una reunión a medias") {
    const Temporal t("roto");
    escribir(t.ruta / "bien.wav", wav(muestras(160)));
    escribir(t.ruta / "roto.mp3", "esto no es audio");
    importar({t.ruta / "bien.wav"}, t.ruta / "sirve");

    CHECK_THROWS_MATCHES(taqui::audio::ingestar({t.ruta / "bien.wav", t.ruta / "roto.mp3"}, t.ruta / "nueva" / "reunion"),
                         ErrorAudio, MessageMatches(ContainsSubstring("roto.mp3")));
    CHECK_FALSE(fs::exists(t.ruta / "nueva"));

    // Sobre una reunión que ya existía, queda como estaba.
    const std::string audio = leer(t.ruta / "sirve" / "audio.wav"), manifiesto = leer(t.ruta / "sirve" / "ingesta.json");
    CHECK_THROWS_AS(taqui::audio::ingestar({t.ruta / "roto.mp3"}, t.ruta / "sirve"), ErrorAudio);
    CHECK(leer(t.ruta / "sirve" / "audio.wav") == audio);
    CHECK(leer(t.ruta / "sirve" / "ingesta.json") == manifiesto);
    int archivos = 0;
    for (const auto& item : fs::recursive_directory_iterator(t.ruta / "sirve")) archivos += item.is_regular_file();
    CHECK(archivos == 3);  // audio.wav, ingesta.json y la copia de la fuente
}

TEST_CASE("importar de nuevo borra lo que dejó una importación matada a medias") {
    const Temporal t("restos");
    escribir(t.ruta / "a.wav", wav(muestras(100)));
    const auto reunion = t.ruta / "r";
    fs::create_directories(reunion / ".ingesta-12345");
    escribir(reunion / ".ingesta-12345" / "001.wav", wav(muestras(50)));  // una copia del audio que quedó suelta

    importar({t.ruta / "a.wav"}, reunion);

    CHECK_FALSE(fs::exists(reunion / ".ingesta-12345"));
}

TEST_CASE("rechaza pedidos que no se pueden cumplir") {
    const Temporal t("pedidos");
    escribir(t.ruta / "a.wav", wav(muestras(160)));
    CHECK_THROWS_AS(taqui::audio::ingestar({}, t.ruta / "r"), ErrorAudio);
    CHECK_THROWS_AS(taqui::audio::ingestar({t.ruta / "falta.wav"}, t.ruta / "r"), ErrorAudio);
    CHECK_THROWS_AS(taqui::audio::ingestar({t.ruta}, t.ruta / "r"), ErrorAudio);
    CHECK_THROWS_MATCHES(taqui::audio::ingestar({t.ruta / "a.wav"}, t.ruta / "r", "no-existe-ffmpeg"), ErrorAudio,
                         MessageMatches(ContainsSubstring("FFmpeg no está instalado")));
    CHECK_FALSE(fs::exists(t.ruta / "r"));
    fs::create_directories(t.ruta / "r");
    escribir(t.ruta / "r" / "audio.wav", wav(muestras(160)));
    CHECK_THROWS_AS(taqui::audio::ingestar({t.ruta / "r" / "audio.wav"}, t.ruta / "r"), ErrorAudio);
}

TEST_CASE("volver a importar no duplica copias ni pisa una distinta con el mismo nombre") {
    const Temporal t("otra-vez");
    const fs::path fuente = t.ruta / "a.wav", reunion = t.ruta / "reunion";
    escribir(fuente, wav(muestras(160)));
    const auto primera = importar({fuente}, reunion);
    CHECK(importar({fuente}, reunion) == primera);
    CHECK(importar({reunion / "fuentes" / "001-a.wav"}, reunion)["fuentes"][0]["fuente"] == "fuentes/001-a.wav");

    escribir(fuente, wav(muestras(320)));
    const auto segunda = importar({fuente}, reunion);

    CHECK(segunda["fuentes"][0]["fuente"] == "fuentes/001-" + taqui::audio::sha256_de(fuente) + ".wav");
    CHECK(leer(reunion / "fuentes" / "001-a.wav") == wav(muestras(160)));
}

TEST_CASE("el manifiesto tiene que corresponder al audio") {
    const Temporal t("contrato");
    escribir(t.ruta / "a.wav", wav(muestras(160)));
    const fs::path reunion = t.ruta / "reunion";
    const nlohmann::json bueno = importar({t.ruta / "a.wav"}, reunion);
    const auto rechaza = [&](const char* puntero, const nlohmann::json& valor) {
        nlohmann::json malo = bueno;
        malo[nlohmann::json::json_pointer(puntero)] = valor;
        escribir(reunion / "ingesta.json", malo.dump());
        CHECK_THROWS_AS(taqui::audio::validar_ingesta(reunion), ErrorAudio);
    };
    rechaza("/version", 2);
    rechaza("/muestras", 161);
    rechaza("/sha256_audio", std::string(64, '0'));
    rechaza("/fuentes/0/fuente", "../a.wav");
    rechaza("/fuentes/0/sha256_fuente", "ABC");
    rechaza("/fuentes/0/inicio_muestra", 1);
    rechaza("/fuentes", nlohmann::json::array());
    rechaza("/fuentes/0", 3);
}

TEST_CASE("la etapa de ingesta se puede pedir por argumentos") {
    const Temporal t("etapa");
    escribir(t.ruta / "a.wav", wav(muestras(16000)));
    const std::string fuente = (t.ruta / "a.wav").string(), reunion = (t.ruta / "reunion").string();
    std::ostringstream salida, errores;

    CHECK(taqui::flujo::correr_etapa({"ingesta", "--reunion", reunion}, salida, errores) == 2);
    CHECK(taqui::flujo::correr_etapa({"otra"}, salida, errores) == 2);
    CHECK(taqui::flujo::correr_etapa({"ingesta", "--reunion", reunion, fuente + "no"}, salida, errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("a.wavno"));
    importar({t.ruta / "a.wav"}, t.ruta / "sonda");  // en Windows sin FFmpeg, hasta acá
    CHECK(taqui::flujo::correr_etapa({"ingesta", "--reunion", reunion, fuente}, salida, errores) == 0);
    CHECK_THAT(salida.str(), ContainsSubstring("1.0 s"));
    CHECK(fs::exists(t.ruta / "reunion" / "ingesta.json"));
}
