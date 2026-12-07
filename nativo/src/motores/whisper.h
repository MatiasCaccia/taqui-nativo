// La única parte que sabe que el texto lo saca whisper.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "motores/instalacion.h"
#include "motores/palabras.h"

namespace taqui::motores {

inline constexpr const char* version_whisper = "1.9.6";
inline constexpr const char* modelo_whisper = "medium";
/// Lo que hay que tener libre en la placa. Medido: el pico fue de 2,2 GiB, y con menos de 1 GiB libre whisper.cpp
/// se cae en vez de devolver un error.
inline constexpr std::uint64_t memoria_necesaria_mib = 2300;

/// El modelo `medium` de whisper.cpp.
const std::vector<Fijado>& fijados_whisper();

/// Comprueba el modelo en `motores`/whisper-1.9.6 y devuelve su ruta.
std::filesystem::path abrir_whisper(const std::filesystem::path& motores,
                                    const std::vector<Fijado>& esperados = fijados_whisper());

/// Una placa de video, dedicada o integrada, en el orden en que las numera whisper.cpp.
struct Grafica {
    std::string nombre;
    bool dedicada;
    std::optional<std::uint64_t> libre_mib = std::nullopt;  ///< vacío si no se sabe
};

/// La primera dedicada. whisper.cpp, si no se le dice, toma la primera de la lista, que puede ser la integrada.
std::optional<std::size_t> grafica_dedicada(const std::vector<Grafica>& graficas);

struct Decodificacion {
    std::vector<SegmentoCrudo> segmentos;
    Vocabulario vocabulario;
};

/// Recibe qué porcentaje del audio va transcripto.
using Avance = std::function<void(int)>;

/// Lo que se le pide a whisper.cpp. Se puede reemplazar para probar sin modelo.
struct MotorWhisper {
    std::function<std::vector<Grafica>()> graficas;
    /// Transcribe en castellano `muestras` de 16 kHz, en la placa indicada o, sin ella, en CPU.
    std::function<Decodificacion(const std::filesystem::path& modelo, const std::vector<float>& muestras,
                                 std::optional<std::size_t> grafica, const Avance& avance)>
        decodificar;
};

/// El whisper.cpp compilado dentro de taqui. Si esta compilación no lo trae, sus funciones lanzan `ErrorMotor`.
MotorWhisper motor_whisper();

}  // namespace taqui::motores
