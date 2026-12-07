// Una reunión inventada, ya transcripta y propia, con audio y dos voces: SPEAKER_00 habla de 0,5 a 6 y de 9,5 a
// 15 s (dos fragmentos, del mismo largo); SPEAKER_01, de 6,5 a 9. La arman las pruebas de la ventana y el programa de mentira.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#include "flujo/anotaciones.h"
#include "flujo/identificacion.h"

inline void crear_reunion_con_voces(const std::filesystem::path& carpeta) {
    std::filesystem::create_directories(carpeta);
    const auto escribir = [&](const char* nombre, const std::string& contenido) {
        std::ofstream(carpeta / nombre, std::ios::binary) << contenido;
    };
    const auto numero = [](std::uint32_t valor, int bytes) {
        std::string salida;
        for (int i = 0; i < bytes; ++i) salida += static_cast<char>((valor >> (8 * i)) & 0xFF);
        return salida;
    };
    const std::string datos(512000, '\0');  // 16 s de silencio
    escribir("audio.wav", "RIFF" + numero(static_cast<std::uint32_t>(36 + datos.size()), 4) + "WAVEfmt " + numero(16, 4) +
                              numero(1, 2) + numero(1, 2) + numero(16000, 4) + numero(32000, 4) + numero(2, 2) +
                              numero(16, 2) + "data" + numero(static_cast<std::uint32_t>(datos.size()), 4) + datos);
    escribir("diarization.json", R"({"segments":[
        {"start":0.5,"end":6.0,"speaker":"SPEAKER_00"},{"start":6.5,"end":9.0,"speaker":"SPEAKER_01"},
        {"start":9.5,"end":15.0,"speaker":"SPEAKER_00"}]})");
    escribir("asr.json", R"({"language":"es","segments":[
        {"start":0.6,"end":1.4,"text":"Arrancamos ya.","words":[{"word":"Arrancamos","start":0.6,"end":1.2},{"word":"ya.","start":1.2,"end":1.4}]},
        {"start":6.6,"end":7.5,"text":"De acuerdo.","words":[{"word":"De","start":6.6,"end":6.8},{"word":"acuerdo.","start":6.8,"end":7.5}]},
        {"start":9.6,"end":10.4,"text":"Sigamos entonces.","words":[{"word":"Sigamos","start":9.6,"end":10.0},{"word":"entonces.","start":10.0,"end":10.4}]}]})");
    escribir("ingesta.json", R"({"duracion_s":16,"fuentes":[]})");
    escribir("diarization.meta.json", "{}");
    taqui::flujo::guardar_nombres(carpeta, std::nullopt);
    // Las cuatro etapas anotadas, como las deja un procesamiento: sin eso no cuenta como completada.
    escribir("workflow.json", R"({"version":2,"estado":"completado","etapa":null,"error":null,"etapas":{}})");
    namespace f = taqui::flujo;
    auto estado = f::leer_estado(carpeta);
    f::anotar_etapa(carpeta, estado, "preparar", "inventada", {"audio.wav", "ingesta.json"});
    f::anotar_etapa(carpeta, estado, "voces", f::clave_de_voces(carpeta), {"diarization.json", "diarization.meta.json"});
    f::anotar_etapa(carpeta, estado, "transcribir", f::clave_de_transcripcion(carpeta), {"asr.json"});
    f::anotar_etapa(carpeta, estado, "asociar", f::clave_de_asociacion(carpeta),
                    {"transcription.json", "transcription.meta.json"});
    f::publicar_estado(carpeta, estado);
}
