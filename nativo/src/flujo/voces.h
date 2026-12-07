#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "flujo/errores.h"
#include "motores/speakrs.h"

namespace taqui::flujo {

/// Se pidió cortar: no queda resultado ni registro de error, y lo anterior sigue como estaba.
struct CorteDeVoces : ErrorFlujo {
    CorteDeVoces() : ErrorFlujo("Cancelado.") {}
};

struct OpcionesVoces {
    std::filesystem::path motores;
    std::string dispositivo = "auto";  ///< auto, cpu o cuda
    std::function<bool()> cancelar;
    std::function<void(const std::string&)> avisar;  ///< lo que conviene saber antes de que termine
    std::vector<motores::Fijado> fijados = motores::fijados();
};

struct Separacion {
    std::string dispositivo;  ///< el que se usó
    std::string motivo_cpu;   ///< por qué no fue la GPU, en modo auto; vacío si no hizo falta
    std::size_t voces = 0, intervenciones = 0;
    double tiempo_s = 0;
};

/// Separa las voces de `audio.wav` y publica `diarization.json` con su meta. Si falla, deja `diarization.error.json` y
/// no toca un resultado anterior. En modo auto prueba la GPU y, si falla, repite en CPU; pidiendo cuda no pasa a CPU.
Separacion separar_voces(const std::filesystem::path& reunion, const OpcionesVoces& opciones);

}  // namespace taqui::flujo
