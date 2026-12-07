// Separar voces: la normalización, las reglas de dispositivo y lo que queda en la carpeta. speakrs es de mentira.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "flujo/etapas.h"
#include "flujo/voces.h"
#include "nucleo/diarizacion.h"

namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
using taqui::flujo::CorteDeVoces;
using taqui::flujo::ErrorFlujo;
using taqui::flujo::OpcionesVoces;
using taqui::flujo::separar_voces;
using taqui::nucleo::normalizar_turnos;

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

/// 10 s de silencio.
std::string wav() {
    const std::string datos(320000, '\0');
    return "RIFF" + numero(static_cast<std::uint32_t>(36 + datos.size()), 4) + "WAVEfmt " + numero(16, 4) + numero(1, 2) +
           numero(1, 2) + numero(16000, 4) + numero(32000, 4) + numero(2, 2) + numero(16, 2) + "data" +
           numero(static_cast<std::uint32_t>(datos.size()), 4) + datos;
}

constexpr const char* rttm =
    "SPEAKER audio 1 3.500 2.500 <NA> <NA> SPEAKER_01 <NA> <NA>\n"
    "SPEAKER audio 1 0.500 3.250 <NA> <NA> SPEAKER_00 <NA> <NA>\n"
    "SPEAKER audio 1 9.000 2.000 <NA> <NA> SPEAKER_00 <NA> <NA>\n";

/// Una reunión de 10 s y una carpeta de motores con el speakrs de mentira.
struct Banco {
    fs::path raiz, reunion, motores, modelos;
    OpcionesVoces opciones;
    std::vector<std::string> avisos;

    explicit Banco(const char* nombre) : raiz(fs::temp_directory_path() / ("taqui-separar-" + std::string(nombre))) {
        fs::remove_all(raiz);
        reunion = raiz / fs::path(u8"reunión uno");
        motores = raiz / "motores";
        modelos = motores / "speakrs-0.8.1" / "modelos";
        fs::create_directories(reunion);
        fs::create_directories(modelos);
        escribir(reunion / "audio.wav", wav());
        const fs::path falso = TAQUI_FALSO_SPEAKRS;
        const std::string binario = "speakrs" + falso.extension().string();
        fs::copy_file(falso, motores / "speakrs-0.8.1" / binario);
        escribir(modelos / "pesos.bin", "pesos de mentira");
        escribir(modelos / "hip.rttm", rttm);
        opciones.motores = motores;
        opciones.fijados = {{binario, taqui::audio::sha256_de(falso)},
                            {"modelos/pesos.bin", taqui::audio::sha256_de_bytes("pesos de mentira")}};
        opciones.avisar = [this](const std::string& aviso) { avisos.push_back(aviso); };
    }
    ~Banco() { fs::remove_all(raiz); }

    std::string llamadas() const { return leer(modelos / "llamadas.txt"); }
    json de(const char* archivo) const { return json::parse(leer(reunion / archivo)); }
};

std::size_t veces(const std::string& texto, const std::string& buscado) {
    std::size_t n = 0;
    for (auto p = texto.find(buscado); p != std::string::npos; p = texto.find(buscado, p + 1)) ++n;
    return n;
}

constexpr const char* esperado = R"({
  "segments": [
    {
      "start": 0.5,
      "end": 3.75,
      "speaker": "SPEAKER_00"
    },
    {
      "start": 3.5,
      "end": 6.0,
      "speaker": "SPEAKER_01"
    },
    {
      "start": 9.0,
      "end": 10.0,
      "speaker": "SPEAKER_00"
    }
  ]
}
)";

}  // namespace

TEST_CASE("Los turnos se recortan al audio y solo se descarta lo que no tiene nada adentro", "[voces]") {
    const auto n = normalizar_turnos({{9.5, 10.4, "A"},
                                      {-0.2, 1.0004, "B"},
                                      {10.0, 11.0, "A"},   // lo que queda dentro desaparece al redondear
                                      {-3.0, 0.0, "A"},    // fuera
                                      {2.0, 2.0004, "A"},  // vacío al redondear
                                      {std::nan(""), 1.0, "A"},
                                      {1.5, 3.0, "A"},
                                      {0.5, 2.0, "B"}},
                                     10.0005);
    CHECK(n.diarizacion.dump() ==
          R"({"segments":[{"start":0.0,"end":1.0,"speaker":"B"},{"start":0.5,"end":2.0,"speaker":"B"},)"
          R"({"start":1.5,"end":3.0,"speaker":"A"},{"start":9.5,"end":10.0,"speaker":"A"}]})");
    CHECK(n.corregidos == 2);
    CHECK(n.descartados == 4);
    CHECK(n.exceso_fin_max_s == 0.3995);
}

TEST_CASE("Separar voces publica diarization.json y su meta, y llama a speakrs sin red ni --exclusive", "[voces]") {
    Banco b("cpu");
    b.opciones.dispositivo = "cpu";
    const auto s = separar_voces(b.reunion, b.opciones);
    CHECK(s.dispositivo == "cpu");
    CHECK(s.voces == 2);
    CHECK(s.intervenciones == 3);
    CHECK(leer(b.reunion / "diarization.json") == esperado);
    const json meta = b.de("diarization.meta.json");
    CHECK(meta.at("diarization_sha256") == taqui::audio::sha256_de(b.reunion / "diarization.json"));
    CHECK(meta.at("audio").at("duracion_s") == 10.0);
    CHECK(meta.at("modo_dispositivo") == "cpu");
    CHECK(meta.at("dispositivo") == "cpu");
    CHECK(meta.at("versiones").at("speakrs") == "0.8.1");
    CHECK(meta.at("segmentos") == 3);
    CHECK(meta.at("segmentos_corregidos") == 1);
    CHECK(meta.at("exceso_fin_max_s") == 1.0);
    CHECK(meta.at("motivo_cpu").is_null());
    const std::string llamada = b.llamadas();
    CHECK_THAT(llamada, ContainsSubstring("diarize\n--mode\ncpu\n--model-dir\n"));
    CHECK_THAT(llamada, ContainsSubstring("--file-id\naudio\n"));
    CHECK(llamada.find("--exclusive") == std::string::npos);
}

TEST_CASE("En automático va a la GPU y, si falla, repite en CPU y avisa por qué", "[voces]") {
    Banco b("auto");
    CHECK(separar_voces(b.reunion, b.opciones).dispositivo == "cuda");
    CHECK(b.avisos.empty());

    escribir(b.modelos / "falla-cuda", "CUDA_ERROR_NO_DEVICE: no hay driver\n");
    const auto s = separar_voces(b.reunion, b.opciones);
    CHECK(s.dispositivo == "cpu");
    CHECK_THAT(s.motivo_cpu, ContainsSubstring("CUDA_ERROR_NO_DEVICE"));
    REQUIRE(b.avisos.size() == 1);
    CHECK_THAT(b.avisos[0], ContainsSubstring("CPU"));
    CHECK_THAT(b.avisos[0], ContainsSubstring("CUDA_ERROR_NO_DEVICE"));
    CHECK_THAT(b.de("diarization.meta.json").at("motivo_cpu").get<std::string>(), ContainsSubstring("no hay driver"));
}

TEST_CASE("Pidiendo cuda no se pasa a CPU, y el resultado anterior queda como estaba", "[voces]") {
    Banco b("cuda");
    separar_voces(b.reunion, b.opciones);
    const std::string antes = leer(b.reunion / "diarization.meta.json");
    escribir(b.modelos / "falla-cuda", "out of memory\n");
    fs::remove(b.modelos / "llamadas.txt");
    b.opciones.dispositivo = "cuda";
    CHECK_THROWS_WITH(separar_voces(b.reunion, b.opciones),
                      ContainsSubstring("out of memory") && ContainsSubstring("--dispositivo cpu"));
    CHECK(veces(b.llamadas(), "--mode\n") == 1);
    CHECK(leer(b.reunion / "diarization.meta.json") == antes);
    const json error = b.de("diarization.error.json");
    CHECK(error.at("etapa") == "dispositivo");
    CHECK(error.at("modo_dispositivo") == "cuda");
    CHECK(error.at("resultado_anterior_conservado") == true);
    CHECK(error.at("run_id_anterior") == b.de("diarization.meta.json").at("run_id"));

    fs::remove(b.modelos / "falla-cuda");
    separar_voces(b.reunion, b.opciones);
    CHECK_FALSE(fs::exists(b.reunion / "diarization.error.json"));
}

TEST_CASE("Con un modelo cambiado o ausente no se ejecuta nada", "[voces]") {
    Banco b("modelo");
    escribir(b.modelos / "pesos.bin", "otros pesos");
    CHECK_THROWS_WITH(separar_voces(b.reunion, b.opciones), ContainsSubstring("pesos.bin"));
    CHECK_FALSE(fs::exists(b.modelos / "llamadas.txt"));
    CHECK(b.de("diarization.error.json").at("etapa") == "modelo");
    fs::remove(b.modelos / "pesos.bin");
    CHECK_THROWS_WITH(separar_voces(b.reunion, b.opciones), ContainsSubstring("pesos.bin"));
    CHECK_FALSE(fs::exists(b.reunion / "diarization.json"));
}

TEST_CASE("Una salida de speakrs que no se entiende no se publica", "[voces]") {
    Banco b("salida");
    b.opciones.dispositivo = "cpu";
    escribir(b.modelos / "hip.rttm", "SPEAKER audio 1 uno dos <NA> <NA> SPEAKER_00 <NA> <NA>\n");
    CHECK_THROWS_AS(separar_voces(b.reunion, b.opciones), ErrorFlujo);
    CHECK_FALSE(fs::exists(b.reunion / "diarization.json"));
    CHECK(b.de("diarization.error.json").at("etapa") == "ejecucion");
}

TEST_CASE("Cancelar termina speakrs enseguida y no deja resultado ni error", "[voces]") {
    Banco b("cancelar");
    escribir(b.modelos / "duerme-cuda", "");
    b.opciones.cancelar = [&] { return fs::exists(b.modelos / "durmiendo"); };
    const auto inicio = std::chrono::steady_clock::now();
    CHECK_THROWS_AS(separar_voces(b.reunion, b.opciones), CorteDeVoces);
    CHECK(std::chrono::steady_clock::now() - inicio < std::chrono::seconds(20));
    CHECK(veces(b.llamadas(), "--mode\n") == 1);  // cancelar no es una falla de la GPU
    CHECK_FALSE(fs::exists(b.reunion / "diarization.json"));
    CHECK_FALSE(fs::exists(b.reunion / "diarization.error.json"));
}

TEST_CASE("Sin audio no se escribe nada; con un audio inservible queda registrado", "[voces]") {
    Banco b("audio");
    fs::remove(b.reunion / "audio.wav");
    CHECK_THROWS_WITH(separar_voces(b.reunion, b.opciones), ContainsSubstring("audio.wav"));
    CHECK_FALSE(fs::exists(b.reunion / "diarization.error.json"));
    escribir(b.reunion / "audio.wav", "esto no es un WAV");
    CHECK_THROWS_AS(separar_voces(b.reunion, b.opciones), ErrorFlujo);
    CHECK(b.de("diarization.error.json").at("etapa") == "audio");
}

TEST_CASE("La etapa voces por terminal: argumentos y motores que faltan", "[voces]") {
    Banco b("terminal");
    std::ostringstream salida, errores;
    const auto reunion = b.reunion.u8string();
    const std::string r(reunion.begin(), reunion.end());
    CHECK(taqui::flujo::correr_etapa({"voces", "--reunion", r, "--dispositivo", "tpu"}, salida, errores) == 2);
    CHECK(taqui::flujo::correr_etapa({"voces"}, salida, errores) == 2);
    errores.str("");
    CHECK(taqui::flujo::correr_etapa({"voces", "--reunion", r, "--motores", (b.raiz / "vacia").string()}, salida,
                                     errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("speakrs"));
}
