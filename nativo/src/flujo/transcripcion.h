#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "flujo/errores.h"
#include "motores/whisper.h"

namespace taqui::flujo {

struct OpcionesTranscripcion {
    std::filesystem::path motores;
    std::string dispositivo = "auto";  ///< auto, cpu o gpu
    std::function<void(const std::string&)> avisar;
    motores::Avance avance;
    std::vector<motores::Fijado> fijados = motores::fijados_whisper();
    motores::MotorWhisper motor = motores::motor_whisper();
};

struct Transcripto {
    std::string dispositivo;  ///< "cpu" o el nombre de la placa
    std::size_t segmentos = 0, palabras = 0;
    double tiempo_s = 0;
};

/// Transcribe `audio.wav` y publica `asr.json`. Si falla, no toca nada. En modo auto usa la placa dedicada y, si no hay,
/// no tiene memoria libre o falla, avisa y usa la CPU; pidiendo gpu, falla.
Transcripto transcribir(const std::filesystem::path& reunion, const OpcionesTranscripcion& opciones);

}  // namespace taqui::flujo
