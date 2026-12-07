// Escuchar un tramo del audio de una reunión. La salida «ninguna» consume el audio sin que suene nada.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <thread>
#include <vector>

#include "audio/reproduccion.h"
#include "audio/wav.h"
#include "unidad/banco.h"

namespace fs = std::filesystem;
using taqui::audio::ErrorAudio;
using taqui::audio::Reproductor;

namespace {

fs::path audio_de_prueba(const char* nombre) {
    const fs::path carpeta = fs::temp_directory_path() / (std::string("taqui-sonido-") + nombre);
    fs::remove_all(carpeta);
    fs::create_directories(carpeta);
    banco::escribir(carpeta / "audio.wav", banco::wav(7));
    return carpeta / "audio.wav";
}

bool deja_de_sonar(const Reproductor& r, std::chrono::milliseconds hasta) {
    const auto fin = std::chrono::steady_clock::now() + hasta;
    while (r.sonando() && std::chrono::steady_clock::now() < fin) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return !r.sonando();
}

}  // namespace

TEST_CASE("Se lee exactamente el tramo pedido de un WAV") {
    const fs::path audio = audio_de_prueba("tramo");
    CHECK(taqui::audio::leer_tramo(audio, 0, 3) == std::vector<float>{7.0F / 32768.0F, 0.0F, 0.0F});
    CHECK(taqui::audio::leer_tramo(audio, 159998, 10).size() == 2);
    CHECK(taqui::audio::leer_tramo(audio, 200000, 10).empty());
}

TEST_CASE("Lo grabado muy bajo se sube a un nivel cómodo para escucharlo") {
    std::vector<float> bajo(1000);
    for (std::size_t i = 0; i < bajo.size(); ++i) bajo[i] = i % 2 ? 0.01F : -0.01F;
    bajo[500] = 0.2F;  // un golpe aislado no decide cuánto se sube, y no satura
    taqui::audio::nivelar(bajo);
    CHECK(bajo[0] == Catch::Approx(-0.5F));
    CHECK(bajo[1] == Catch::Approx(0.5F));
    CHECK(bajo[500] == 1.0F);
}

TEST_CASE("Lo que ya se oye bien no se toca y el silencio no se vuelve ruido") {
    std::vector<float> fuerte{0.8F, -0.8F, 0.1F};
    taqui::audio::nivelar(fuerte);
    CHECK(fuerte == std::vector<float>{0.8F, -0.8F, 0.1F});

    std::vector<float> casi_nada(1000, 0.0001F);  // a lo sumo 40 dB más
    taqui::audio::nivelar(casi_nada);
    CHECK(casi_nada[0] == Catch::Approx(0.01F));

    std::vector<float> silencio(100, 0.0F), vacio;
    taqui::audio::nivelar(silencio);
    taqui::audio::nivelar(vacio);
    CHECK(silencio == std::vector<float>(100, 0.0F));
}

TEST_CASE("Un tramo suena lo que dura, sin hacer esperar") {
    const fs::path audio = audio_de_prueba("dura");
    Reproductor r(Reproductor::Salida::ninguna);
    CHECK_FALSE(r.sonando());
    const auto inicio = std::chrono::steady_clock::now();
    r.tocar(audio, 1000, 400);
    CHECK(r.sonando());
    CHECK(std::chrono::steady_clock::now() - inicio < std::chrono::milliseconds(350));
    CHECK(deja_de_sonar(r, std::chrono::seconds(5)));
    CHECK(std::chrono::steady_clock::now() - inicio >= std::chrono::milliseconds(300));
}

TEST_CASE("Se puede parar y pasar a otro tramo") {
    const fs::path audio = audio_de_prueba("parar");
    Reproductor r(Reproductor::Salida::ninguna);
    r.tocar(audio, 0, 9000);
    r.tocar(audio, 500, 9000);
    CHECK(r.sonando());
    r.parar();
    CHECK_FALSE(r.sonando());
    r.parar();
}

TEST_CASE("Pedir un tramo que no existe explica por qué") {
    Reproductor r(Reproductor::Salida::ninguna);
    CHECK_THROWS_AS(r.tocar("no-existe.wav", 0, 100), ErrorAudio);
    CHECK_THROWS_AS(r.tocar(audio_de_prueba("fuera"), 60000, 100), ErrorAudio);
    CHECK_FALSE(r.sonando());
}
