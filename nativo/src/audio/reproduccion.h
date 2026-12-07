// Escuchar un tramo del audio de una reunión por la salida del sistema.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "audio/errores.h"

namespace taqui::audio {

/// Sube lo grabado bajo hasta un nivel cómodo, a lo sumo 40 dB; lo que ya se oye bien queda igual. Es solo para
/// escuchar: no se aplica a ningún archivo.
void nivelar(std::vector<float>& muestras);

class Reproductor {
public:
    enum class Salida {
        sistema,  ///< los parlantes o auriculares elegidos en el sistema
        ninguna,  ///< consume el audio a su ritmo sin que suene nada, para las pruebas
    };
    explicit Reproductor(Salida salida = Salida::sistema);
    ~Reproductor();
    Reproductor(const Reproductor&) = delete;
    Reproductor& operator=(const Reproductor&) = delete;

    /// Corta lo que estuviera sonando y empieza el tramo ya nivelado, sin esperar a que termine. `wav` es de 16 kHz, mono y PCM16.
    /// Lanza `ErrorAudio` si no se puede leer, si el tramo cae fuera o si no se puede abrir la salida.
    void tocar(const std::filesystem::path& wav, std::uint64_t desde_ms, std::uint64_t cuantos_ms);
    void parar();
    bool sonando() const;

private:
    struct Equipo;
    Salida salida_;
    std::unique_ptr<Equipo> equipo_;
};

}  // namespace taqui::audio
