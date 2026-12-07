#include "audio/mezcla.h"

#include <algorithm>
#include <cmath>

#include "audio/wav.h"

namespace taqui::audio {
namespace {

constexpr std::size_t atraso_maximo = frecuencia_hz, para_el_tono = 10 * frecuencia_hz;
constexpr float rampa = frecuencia_hz / 100;  // 10 ms

}  // namespace

float ganancia_de(const Control& control) {
    if (control.silencio || control.volumen_db <= volumen_minimo_db) return 0.0F;
    return static_cast<float>(std::pow(10.0, std::min(control.volumen_db, volumen_maximo_db) / 20.0));
}

Mezcla::Mezcla(std::size_t fuentes) : fuentes_(fuentes) {}

void Mezcla::ajustar(std::size_t fuente, float ganancia) {
    Fuente& f = fuentes_.at(fuente);
    f.objetivo = ganancia;
    if (escritas_ == 0) f.ganancia = ganancia;
    f.paso = (f.objetivo - f.ganancia) / rampa;
}

Niveles Mezcla::tramo() {
    Niveles n;
    n.segundos = static_cast<double>(escritas_) / frecuencia_hz;
    const auto raiz = [&](double suma2) {
        return tramo_muestras_ ? std::sqrt(suma2 / static_cast<double>(tramo_muestras_)) : 0.0;
    };
    for (std::size_t i = 0; i < std::min<std::size_t>(2, fuentes_.size()); ++i) {
        Fuente& f = fuentes_[i];
        n.rms[i] = raiz(f.tramo_suma2);
        n.pico[i] = f.tramo_pico;
        n.entrada_rms[i] = raiz(f.tramo_entrada_suma2);
        n.entrada_pico[i] = f.tramo_entrada_pico;
        f.tramo_suma2 = f.tramo_entrada_suma2 = 0;
        f.tramo_pico = f.tramo_entrada_pico = 0;
    }
    n.saturadas = saturadas_ - saturadas_contadas_;
    saturadas_contadas_ = saturadas_;
    tramo_muestras_ = 0;
    return n;
}

void Mezcla::agregar(std::size_t fuente, const std::vector<float>& muestras) {
    Fuente& f = fuentes_[fuente];
    const std::size_t tarde = std::min(f.deuda, muestras.size());
    f.deuda -= tarde;
    f.pendiente.insert(f.pendiente.end(), muestras.begin() + static_cast<std::ptrdiff_t>(tarde), muestras.end());
}

void Mezcla::alinear(const std::vector<std::size_t>& silencio) {
    for (std::size_t i = 0; i < fuentes_.size(); ++i)
        fuentes_[i].pendiente.insert(fuentes_[i].pendiente.begin(), silencio.at(i), 0.0F);
    alineada_ = true;
}

std::vector<float> Mezcla::sacar(bool final) {
    if (!alineada_ || fuentes_.empty()) return {};
    std::size_t menor = fuentes_[0].pendiente.size(), mayor = menor;
    for (const Fuente& f : fuentes_) {
        menor = std::min(menor, f.pendiente.size());
        mayor = std::max(mayor, f.pendiente.size());
    }
    std::size_t van = final ? mayor : menor;
    if (!final && mayor > van + atraso_maximo) van = mayor - atraso_maximo;
    if (van == 0) return {};
    std::vector<float> suma(van, 0.0F);
    for (Fuente& f : fuentes_) {
        const std::size_t hay = std::min(f.pendiente.size(), van);
        for (std::size_t i = 0; i < van; ++i) {
            if (f.ganancia != f.objetivo) {
                f.ganancia += f.paso;
                const bool llego = f.paso == 0 || (f.paso > 0 ? f.ganancia >= f.objetivo : f.ganancia <= f.objetivo);
                if (llego) f.ganancia = f.objetivo;
            }
            if (i >= hay) continue;  // lo que falta es silencio, pero la rampa sigue
            const float x = f.pendiente[i], y = x * f.ganancia;
            suma[i] += y;
            f.suma2 += static_cast<double>(x) * x;
            f.pico = std::max(f.pico, std::fabs(x));
            f.tramo_entrada_suma2 += static_cast<double>(x) * x;
            f.tramo_entrada_pico = std::max(f.tramo_entrada_pico, std::fabs(x));
            f.tramo_suma2 += static_cast<double>(y) * y;
            f.tramo_pico = std::max(f.tramo_pico, std::fabs(y));
        }
        if (escritas_ < para_el_tono) {
            f.comienzo.insert(f.comienzo.end(), f.pendiente.begin(), f.pendiente.begin() + static_cast<std::ptrdiff_t>(hay));
            f.comienzo.resize(static_cast<std::size_t>(escritas_) + van, 0.0F);
        }
        if (hay < van && !final) {
            f.rellenadas += van - hay;
            f.deuda += van - hay;
        }
        f.pendiente.erase(f.pendiente.begin(), f.pendiente.begin() + static_cast<std::ptrdiff_t>(hay));
    }
    for (float& x : suma) {
        saturadas_ += std::fabs(x) > 1.0F ? 1U : 0U;
        x = std::clamp(x, -1.0F, 1.0F);
    }
    escritas_ += van;
    tramo_muestras_ += van;
    return suma;
}

double Mezcla::rms(std::size_t fuente) const {
    return escritas_ == 0 ? 0.0 : std::sqrt(fuentes_[fuente].suma2 / static_cast<double>(escritas_));
}

}  // namespace taqui::audio
