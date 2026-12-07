// Para las compilaciones sin whisper.cpp (opción TAQUI_WHISPER apagada).
#include "motores/whisper.h"

namespace taqui::motores {
namespace {

ErrorMotor ausente() { return ErrorMotor("modelo", "Esta compilación de taqui no incluye la transcripción."); }

}  // namespace

MotorWhisper motor_whisper() {
    return {[]() -> std::vector<Grafica> { throw ausente(); },
            [](const std::filesystem::path&, const std::vector<float>&, std::optional<std::size_t>, const Avance&) -> Decodificacion {
                throw ausente();
            }};
}

}  // namespace taqui::motores
