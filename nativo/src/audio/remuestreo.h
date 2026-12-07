#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "audio/errores.h"

namespace taqui::audio {

/// Pasa una señal mono de `desde_hz` a 16 kHz por tandas, como la va entregando la captura.
class Remuestreo {
public:
    explicit Remuestreo(std::uint32_t desde_hz);
    ~Remuestreo();
    Remuestreo(const Remuestreo&) = delete;
    Remuestreo& operator=(const Remuestreo&) = delete;

    std::vector<float> pasar(const std::vector<float>& muestras);

private:
    struct Estado;
    std::unique_ptr<Estado> estado_;
};

}  // namespace taqui::audio
