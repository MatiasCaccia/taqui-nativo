// Transcribir: qué placa se usa, qué recibe el motor y qué queda en la carpeta. El motor es de mentira.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "audio/huella.h"
#include "flujo/etapas.h"
#include "flujo/transcripcion.h"

namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using taqui::flujo::ErrorFlujo;
using taqui::flujo::OpcionesTranscripcion;
using taqui::flujo::transcribir;
using taqui::motores::Decodificacion;
using taqui::motores::Grafica;
using taqui::motores::grafica_dedicada;

namespace {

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

/// 1 s: la primera muestra a media escala, la segunda a media escala negativa y el resto en silencio.
std::string wav() {
    std::string datos = numero(16384, 2) + numero(49152, 2) + std::string(31996, '\0');
    return "RIFF" + numero(static_cast<std::uint32_t>(36 + datos.size()), 4) + "WAVEfmt " + numero(16, 4) + numero(1, 2) +
           numero(1, 2) + numero(16000, 4) + numero(32000, 4) + numero(2, 2) + numero(16, 2) + "data" +
           numero(static_cast<std::uint32_t>(datos.size()), 4) + datos;
}

Decodificacion hola() {
    return {{{0, 1000, " Hola.", {{100, " Hola", 50}, {101, ".", 60}, {50414, "[_TT_50]", -1}}}}, {50257, 50364}};
}

constexpr const char* esperado = R"({
  "language": "es",
  "segments": [
    {
      "start": 0.0,
      "end": 0.5,
      "text": "Hola.",
      "words": [
        {
          "word": "Hola.",
          "start": 0.0,
          "end": 0.5
        }
      ]
    }
  ]
})";

/// Una reunión y una carpeta de motores con un modelo de mentira; el motor anota con qué lo llamaron.
struct Banco {
    fs::path raiz, reunion, motores;
    OpcionesTranscripcion opciones;
    std::vector<Grafica> graficas{{"Integrada", false}, {"Dedicada", true}};
    std::vector<std::optional<std::size_t>> pedidas;
    std::vector<float> muestras;
    fs::path modelo;
    std::vector<std::string> avisos;
    std::string falla, falla_en_placa;
    Decodificacion respuesta = hola();

    explicit Banco(const char* nombre) : raiz(fs::temp_directory_path() / ("taqui-texto-" + std::string(nombre))) {
        fs::remove_all(raiz);
        reunion = raiz / "reunion";
        motores = raiz / "motores";
        fs::create_directories(reunion);
        fs::create_directories(motores / "whisper-1.9.6");
        escribir(reunion / "audio.wav", wav());
        escribir(motores / "whisper-1.9.6" / "ggml-medium.bin", "modelo de mentira");
        opciones.motores = motores;
        opciones.fijados = {{"ggml-medium.bin", taqui::audio::sha256_de_bytes("modelo de mentira")}};
        opciones.avisar = [this](const std::string& aviso) { avisos.push_back(aviso); };
        opciones.motor.graficas = [this] { return graficas; };
        opciones.motor.decodificar = [this](const fs::path& ruta, const std::vector<float>& audio,
                                            std::optional<std::size_t> grafica, const taqui::motores::Avance& avance) {
            pedidas.push_back(grafica);
            if (grafica && !falla_en_placa.empty()) throw taqui::motores::ErrorMotor("ejecucion", falla_en_placa);
            if (avance) {
                avance(0);
                avance(50);
            }
            modelo = ruta;
            muestras = audio;
            if (!falla.empty()) throw taqui::motores::ErrorMotor("ejecucion", falla);
            return respuesta;
        };
    }
    ~Banco() { fs::remove_all(raiz); }
};

}  // namespace

TEST_CASE("Se elige la primera placa dedicada, aunque la integrada figure antes", "[transcripcion]") {
    CHECK(grafica_dedicada({{"Intel", false}, {"RTX", true}}) == std::optional<std::size_t>(1));
    CHECK(grafica_dedicada({{"A", true}, {"B", true}}) == std::optional<std::size_t>(0));
    CHECK_FALSE(grafica_dedicada({{"Intel", false}}).has_value());
    CHECK_FALSE(grafica_dedicada({}).has_value());
}

TEST_CASE("Transcribir publica asr.json como la app en Python, usando la placa dedicada", "[transcripcion]") {
    Banco b("auto");
    const auto t = transcribir(b.reunion, b.opciones);
    CHECK(t.dispositivo == "Dedicada");
    CHECK(t.segmentos == 1);
    CHECK(t.palabras == 1);
    CHECK(leer(b.reunion / "asr.json") == esperado);
    REQUIRE(b.pedidas.size() == 1);
    CHECK(b.pedidas[0] == std::optional<std::size_t>(1));
    CHECK(b.modelo == b.motores / "whisper-1.9.6" / "ggml-medium.bin");
    REQUIRE(b.muestras.size() == 16000);
    CHECK(b.muestras[0] == 0.5F);
    CHECK(b.muestras[1] == -0.5F);
    CHECK(b.avisos.empty());
}

TEST_CASE("Sin placa dedicada, en automático va a CPU y avisa; pidiendo gpu falla", "[transcripcion]") {
    Banco b("sin-placa");
    b.graficas = {{"Integrada", false}};
    CHECK(transcribir(b.reunion, b.opciones).dispositivo == "cpu");
    REQUIRE(b.pedidas.size() == 1);
    CHECK_FALSE(b.pedidas[0].has_value());
    REQUIRE(b.avisos.size() == 1);
    CHECK_THAT(b.avisos[0], ContainsSubstring("CPU"));

    fs::remove(b.reunion / "asr.json");
    b.opciones.dispositivo = "gpu";
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones), ContainsSubstring("--dispositivo cpu"));
    CHECK(b.pedidas.size() == 1);
    CHECK_FALSE(fs::exists(b.reunion / "asr.json"));
}

TEST_CASE("Pidiendo cpu no se toca la placa", "[transcripcion]") {
    Banco b("cpu");
    b.opciones.dispositivo = "cpu";
    b.opciones.motor.graficas = []() -> std::vector<Grafica> { throw taqui::motores::ErrorMotor("dispositivo", "no"); };
    CHECK(transcribir(b.reunion, b.opciones).dispositivo == "cpu");
    CHECK_FALSE(b.pedidas.at(0).has_value());
    CHECK(b.avisos.empty());
}

TEST_CASE("El avance del motor llega a quien lo pidió", "[transcripcion]") {
    Banco b("avance");
    std::vector<int> porcentajes;
    b.opciones.avance = [&](int p) { porcentajes.push_back(p); };
    transcribir(b.reunion, b.opciones);
    CHECK(porcentajes == std::vector<int>{0, 50});
}

TEST_CASE("Con poca memoria libre en la placa no se la intenta usar", "[transcripcion]") {
    Banco b("poca-memoria");
    b.graficas = {{"Dedicada", true, 900}};
    CHECK(transcribir(b.reunion, b.opciones).dispositivo == "cpu");
    CHECK_FALSE(b.pedidas.at(0).has_value());
    REQUIRE(b.avisos.size() == 1);
    CHECK_THAT(b.avisos[0], ContainsSubstring("900 MiB"));

    fs::remove(b.reunion / "asr.json");
    b.opciones.dispositivo = "gpu";
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones),
                      ContainsSubstring("900 MiB") && ContainsSubstring("--dispositivo cpu"));
    CHECK(b.pedidas.size() == 1);
    CHECK_FALSE(fs::exists(b.reunion / "asr.json"));

    b.graficas = {{"Dedicada", true, 5000}};
    CHECK(transcribir(b.reunion, b.opciones).dispositivo == "Dedicada");
}

TEST_CASE("Si la placa falla, en automático se repite en CPU; pidiendo gpu no", "[transcripcion]") {
    Banco b("falla-placa");
    b.falla_en_placa = "se acabó la memoria";
    CHECK(transcribir(b.reunion, b.opciones).dispositivo == "cpu");
    REQUIRE(b.pedidas.size() == 2);
    CHECK_FALSE(b.pedidas[1].has_value());
    REQUIRE(b.avisos.size() == 1);
    CHECK_THAT(b.avisos[0], ContainsSubstring("se acabó la memoria") && ContainsSubstring("CPU"));

    fs::remove(b.reunion / "asr.json");
    b.opciones.dispositivo = "gpu";
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones),
                      ContainsSubstring("se acabó la memoria") && ContainsSubstring("--dispositivo cpu"));
    CHECK(b.pedidas.size() == 3);
    CHECK_FALSE(fs::exists(b.reunion / "asr.json"));
}

TEST_CASE("Si el motor falla o no hay marcas DTW, lo anterior queda como estaba", "[transcripcion]") {
    Banco b("falla");
    escribir(b.reunion / "asr.json", "anterior");
    b.falla = "sin memoria";
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones), ContainsSubstring("sin memoria"));
    b.falla.clear();
    b.respuesta.segmentos[0].tokens[0].t_dtw = -1;
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones), ContainsSubstring("DTW"));
    CHECK(leer(b.reunion / "asr.json") == "anterior");
}

TEST_CASE("Con el modelo cambiado o sin audio no se llama al motor", "[transcripcion]") {
    Banco b("modelo");
    escribir(b.motores / "whisper-1.9.6" / "ggml-medium.bin", "otro modelo");
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones), ContainsSubstring("ggml-medium.bin"));
    fs::remove(b.reunion / "audio.wav");
    CHECK_THROWS_WITH(transcribir(b.reunion, b.opciones), ContainsSubstring("audio.wav"));
    CHECK(b.pedidas.empty());
}

TEST_CASE("La etapa transcribir por terminal: argumentos y modelo que falta", "[transcripcion]") {
    Banco b("terminal");
    std::ostringstream salida, errores;
    const std::string r = b.reunion.string();
    CHECK(taqui::flujo::correr_etapa({"transcribir", "--reunion", r, "--dispositivo", "cuda"}, salida, errores) == 2);
    errores.str("");
    CHECK(taqui::flujo::correr_etapa({"transcribir", "--reunion", r, "--motores", (b.raiz / "vacia").string()}, salida,
                                     errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("ggml-medium.bin"));
}
