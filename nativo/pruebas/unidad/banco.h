// Una reunión de mentira en una carpeta temporal, con las dos etapas pesadas reemplazadas. La comparten las pruebas de
// procesar y de exportar y borrar.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/ingesta.h"
#include "flujo/procesamiento.h"

namespace banco {

namespace fs = std::filesystem;
using nlohmann::json;
using taqui::flujo::ErrorFlujo;
using taqui::flujo::OpcionesProceso;
using taqui::flujo::procesar;
using Etapas = std::vector<std::string>;

inline void escribir(const fs::path& ruta, const std::string& contenido) { std::ofstream(ruta, std::ios::binary) << contenido; }

inline std::string leer(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
}

inline std::string numero(std::uint32_t valor, int bytes) {
    std::string salida;
    for (int i = 0; i < bytes; ++i) salida += static_cast<char>((valor >> (8 * i)) & 0xFF);
    return salida;
}

/// 10 s de audio; `marca` cambia su contenido.
inline std::string wav(int marca) {
    std::string datos(320000, '\0');
    datos[0] = static_cast<char>(marca);
    return "RIFF" + numero(static_cast<std::uint32_t>(36 + datos.size()), 4) + "WAVEfmt " + numero(16, 4) + numero(1, 2) +
           numero(1, 2) + numero(16000, 4) + numero(32000, 4) + numero(2, 2) + numero(16, 2) + "data" +
           numero(static_cast<std::uint32_t>(datos.size()), 4) + datos;
}

inline constexpr const char* diarizacion = R"({"segments":[{"start":0.5,"end":3.0,"speaker":"SPEAKER_00"},
    {"start":3.5,"end":6.0,"speaker":"SPEAKER_01"}]})";
inline constexpr const char* asr = R"({"language":"es","segments":[
    {"start":0.6,"end":1.4,"text":"Arrancamos ya.","words":[{"word":"Arrancamos","start":0.6,"end":1.2},{"word":"ya.","start":1.2,"end":1.4}]},
    {"start":3.6,"end":4.5,"text":"De acuerdo.","words":[{"word":"De","start":3.6,"end":3.8},{"word":"acuerdo.","start":3.8,"end":4.5}]}]})";

struct Banco {
    fs::path raiz, reunion, fuente;
    std::vector<std::vector<std::string>> pedidos;
    std::string falla_en;
    std::vector<std::string> dicho;
    OpcionesProceso opciones;

    explicit Banco(const char* nombre) : raiz(fs::temp_directory_path() / ("taqui-proceso-" + std::string(nombre))) {
        fs::remove_all(raiz);
        fs::create_directories(raiz);
        reunion = raiz / "reunion";
        fuente = raiz / "charla.wav";
        escribir(fuente, wav(1));
        opciones.fuentes = {fuente};
        opciones.motores = raiz / "motores";
        opciones.decir = [this](const std::string& linea) { dicho.push_back(linea); };
        opciones.correr = [this](const std::vector<std::string>& argumentos,
                                 const std::function<void(const std::string&)>& linea, const std::function<bool()>&) {
            pedidos.push_back(argumentos);
            const std::string& etapa = argumentos.at(0);
            if (etapa == falla_en) throw ErrorFlujo("se rompió " + etapa);
            linea("trabajando en " + etapa);
            const fs::path carpeta = fs::path(argumentos.at(2));
            if (etapa == "voces") {
                escribir(carpeta / "diarization.json", diarizacion);
                escribir(carpeta / "diarization.meta.json", "{}");
            } else {
                escribir(carpeta / "asr.json", asr);
            }
        };
    }
    ~Banco() { fs::remove_all(raiz); }

    json estado() const { return json::parse(leer(reunion / "workflow.json")); }
    Etapas pedidas() const {
        Etapas e;
        for (const auto& p : pedidos) e.push_back(p.at(0));
        return e;
    }
};

inline taqui::flujo::Procesado correr(Banco& b) {
    try {
        return procesar(b.reunion, b.opciones);
    } catch (const std::runtime_error& error) {
#ifdef _WIN32
        if (std::string(error.what()).find("FFmpeg no está instalado") != std::string::npos) SKIP("sin FFmpeg");
#endif
        throw;
    }
}

/// Para las pruebas que esperan un fallo al procesar: el salto de Windows sin FFmpeg no puede ir dentro de un CHECK.
inline void exigir_ffmpeg(const Banco& b) {
#ifdef _WIN32
    try {
        taqui::audio::ingestar({b.fuente}, b.raiz / "sonda");
    } catch (const std::runtime_error& error) {
        if (std::string(error.what()).find("FFmpeg no está instalado") != std::string::npos) SKIP("sin FFmpeg");
        throw;
    }
#else
    static_cast<void>(b);
#endif
}

}  // namespace banco
