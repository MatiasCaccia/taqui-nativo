#include "audio/reproduccion.h"

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <vector>

#include "audio/wav.h"

namespace taqui::audio {
namespace {

/// Silencio que se entrega al final para que la salida llegue a hacer sonar lo último.
constexpr std::size_t cola = frecuencia_hz / 5;

/// A qué altura se lleva lo más fuerte de lo habitual (−6 dB) y cuánto se sube como máximo (40 dB).
constexpr float comodo = 0.5F, ganancia_maxima = 100.0F;

}  // namespace

void nivelar(std::vector<float>& muestras) {
    if (muestras.empty()) return;
    std::vector<float> alturas(muestras.size());
    std::transform(muestras.begin(), muestras.end(), alturas.begin(), [](float m) { return std::fabs(m); });
    // El percentil 99,5: así un golpe aislado no decide por todo el fragmento.
    const auto cual = alturas.begin() + static_cast<std::ptrdiff_t>((alturas.size() - 1) * 995 / 1000);
    std::nth_element(alturas.begin(), cual, alturas.end());
    if (*cual <= 0.0F) return;
    const float ganancia = std::min(comodo / *cual, ganancia_maxima);
    if (ganancia <= 1.0F) return;
    for (float& m : muestras) m = std::clamp(m * ganancia, -1.0F, 1.0F);
}

/// Lo que dura una reproducción. El audio lo pide un hilo de miniaudio.
struct Reproductor::Equipo {
    std::vector<float> muestras;
    std::atomic<std::size_t> entregadas{0};
    ma_context contexto{};
    ma_device aparato{};
    bool con_contexto = false, con_aparato = false;

    static void entregar(ma_device* aparato, void* salida, const void*, ma_uint32 pedidas) {
        auto& equipo = *static_cast<Equipo*>(aparato->pUserData);
        const std::size_t desde = equipo.entregadas.load();
        const std::size_t quedan = desde < equipo.muestras.size() ? equipo.muestras.size() - desde : 0;
        const std::size_t van = std::min<std::size_t>(quedan, pedidas);
        if (van > 0) std::memcpy(salida, equipo.muestras.data() + desde, van * sizeof(float));  // el resto ya es silencio
        equipo.entregadas.store(desde + pedidas);
    }

    ~Equipo() {
        if (con_aparato) ma_device_uninit(&aparato);  // espera a que el hilo suelte
        if (con_contexto) ma_context_uninit(&contexto);
    }
};

Reproductor::Reproductor(Salida salida) : salida_(salida) {}
Reproductor::~Reproductor() = default;

void Reproductor::tocar(const std::filesystem::path& wav, std::uint64_t desde_ms, std::uint64_t cuantos_ms) {
    parar();
    constexpr std::uint64_t por_ms = frecuencia_hz / 1000;
    auto equipo = std::make_unique<Equipo>();
    equipo->muestras = leer_tramo(wav, desde_ms * por_ms, cuantos_ms * por_ms);
    if (equipo->muestras.empty()) throw ErrorAudio("Ese fragmento cae fuera del audio.");
    nivelar(equipo->muestras);

    // Sin la salida «null» en la lista: si no hay ninguna de verdad, que se sepa.
    const ma_backend del_sistema[] = {ma_backend_pulseaudio, ma_backend_alsa, ma_backend_wasapi, ma_backend_dsound,
                                      ma_backend_coreaudio};
    const ma_backend muda[] = {ma_backend_null};
    const bool real = salida_ == Salida::sistema;
    ma_context_config del_contexto = ma_context_config_init();
    del_contexto.pulse.pApplicationName = "Taquí";
    const auto fallar = [] { throw ErrorAudio("No se pudo abrir la salida de audio."); };
    if (ma_context_init(real ? del_sistema : muda, real ? static_cast<ma_uint32>(std::size(del_sistema)) : 1,
                        &del_contexto, &equipo->contexto) != MA_SUCCESS)
        fallar();
    equipo->con_contexto = true;
    ma_device_config pedido = ma_device_config_init(ma_device_type_playback);
    pedido.playback.format = ma_format_f32;
    pedido.playback.channels = 1;
    pedido.sampleRate = frecuencia_hz;
    pedido.dataCallback = &Equipo::entregar;
    pedido.pUserData = equipo.get();
    if (ma_device_init(&equipo->contexto, &pedido, &equipo->aparato) != MA_SUCCESS) fallar();
    equipo->con_aparato = true;
    if (ma_device_start(&equipo->aparato) != MA_SUCCESS) fallar();
    equipo_ = std::move(equipo);
}

void Reproductor::parar() { equipo_.reset(); }

bool Reproductor::sonando() const { return equipo_ && equipo_->entregadas.load() < equipo_->muestras.size() + cola; }

}  // namespace taqui::audio
