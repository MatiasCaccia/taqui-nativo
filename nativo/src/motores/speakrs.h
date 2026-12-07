// La única parte que sabe que las voces las separa speakrs (docs/adr/0002).
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "motores/errores.h"
#include "motores/instalacion.h"
#include "nucleo/diarizacion.h"

namespace taqui::motores {

inline constexpr const char* version_speakrs = "0.8.1";
inline constexpr const char* revision_modelos = "67f963b6a1d94fcd4678948237b3cc8bd69bf1d8";  // la que fija el binario

/// El binario y los modelos de speakrs 0.8.1.
const std::vector<Fijado>& fijados();

struct Speakrs {
    std::filesystem::path binario, modelos;
};

/// Comprueba que en `motores`/speakrs-0.8.1 esté cada archivo fijado, con su SHA-256.
Speakrs abrir_speakrs(const std::filesystem::path& motores, const std::vector<Fijado>& esperados = fijados());

enum class Dispositivo { cpu, cuda };

/// Corre speakrs sobre un WAV y devuelve sus turnos, con solapamientos. Si `cancelar` pasa a dar verdadero, termina el
/// proceso y lanza `Cancelado`.
std::vector<nucleo::TurnoCrudo> separar(const Speakrs& speakrs, const std::filesystem::path& wav, Dispositivo dispositivo,
                                        const std::function<bool()>& cancelar = {});

}  // namespace taqui::motores
