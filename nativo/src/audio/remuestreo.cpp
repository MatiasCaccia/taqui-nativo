#include "audio/remuestreo.h"

#include <miniaudio.h>

#include <cmath>

#include "audio/wav.h"

namespace taqui::audio {
namespace {

// Cuando a un sonido le sigue silencio exacto, el filtro queda calculando con números subnormales, mucho más lentos.
// Un resto continuo inaudible (billones de veces menor que un paso de PCM16) lo mantiene lejos de ahí, y en la salida
// lo que no llegue a `nada` vuelve a ser cero.
constexpr float piso = 1e-18F, nada = 1e-15F;

}  // namespace

struct Remuestreo::Estado {
    ma_resampler ma{};
    std::uint32_t desde_hz = 0;
};

Remuestreo::Remuestreo(std::uint32_t desde_hz) : estado_(std::make_unique<Estado>()) {
    estado_->desde_hz = desde_hz;
    ma_resampler_config pedido =
        ma_resampler_config_init(ma_format_f32, 1, desde_hz, frecuencia_hz, ma_resample_algorithm_linear);
    pedido.linear.lpfOrder = 8;
    if (ma_resampler_init(&pedido, nullptr, &estado_->ma) != MA_SUCCESS)
        throw ErrorAudio("No se pudo preparar el remuestreo.");
}

Remuestreo::~Remuestreo() { ma_resampler_uninit(&estado_->ma, nullptr); }

std::vector<float> Remuestreo::pasar(const std::vector<float>& muestras) {
    if (muestras.empty()) return {};
    std::vector<float> entrada(muestras);
    for (float& v : entrada) v += piso;
    std::vector<float> salida(muestras.size() * frecuencia_hz / estado_->desde_hz + 64);
    ma_uint64 entran = entrada.size(), salen = salida.size();
    if (ma_resampler_process_pcm_frames(&estado_->ma, entrada.data(), &entran, salida.data(), &salen) != MA_SUCCESS ||
        entran != muestras.size())
        throw ErrorAudio("No se pudo remuestrear lo grabado.");
    salida.resize(static_cast<std::size_t>(salen));
    for (float& v : salida)
        if (std::fabs(v) < nada) v = 0.0F;
    return salida;
}

}  // namespace taqui::audio
