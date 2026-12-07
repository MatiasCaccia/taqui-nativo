#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "audio/medicion.h"

namespace taqui::audio {

inline constexpr double volumen_minimo_db = -60.0, volumen_maximo_db = 12.0;  ///< el mínimo ya es silencio

/// Lo que se pide para una fuente desde el mezclador.
struct Control {
    double volumen_db = 0;
    bool silencio = false;
    bool operator==(const Control&) const = default;
};

/// La ganancia lineal que corresponde: exactamente 1 en 0 dB y 0 en silencio.
float ganancia_de(const Control& control);

/// Junta las fuentes de una grabación, ya en mono y a 16 kHz: las alinea al arrancar y las suma a medida que llegan,
/// cada una con su ganancia (1 mientras no se pida otra). Si una se atrasa más de un segundo, sigue con silencio en su
/// lugar y descarta después lo que llegue tarde. Mide cada fuente antes de la ganancia.
class Mezcla {
public:
    explicit Mezcla(std::size_t fuentes);

    void agregar(std::size_t fuente, const std::vector<float>& muestras);
    /// Pone delante de cada fuente el silencio que le falta para arrancar junto con la primera.
    void alinear(const std::vector<std::size_t>& silencio);
    /// La ganancia de una fuente desde lo próximo que se saque. Se llega en una rampa de 10 ms, salvo que todavía no se
    /// haya escrito nada.
    void ajustar(std::size_t fuente, float ganancia);
    /// Los niveles de las dos primeras fuentes desde la vez anterior.
    Niveles tramo();
    /// Lo que ya se puede escribir, recortado a ±1. Vacío hasta alinear. Con `final`, todo lo que quede.
    std::vector<float> sacar(bool final = false);

    std::uint64_t saturadas() const { return saturadas_; }
    double rms(std::size_t fuente) const;
    float pico(std::size_t fuente) const { return fuentes_[fuente].pico; }
    std::uint64_t rellenadas(std::size_t fuente) const { return fuentes_[fuente].rellenadas; }
    /// Los primeros 10 s de esa fuente, ya alineada: para buscar el tono de prueba.
    const std::vector<float>& comienzo(std::size_t fuente) const { return fuentes_[fuente].comienzo; }

private:
    struct Fuente {
        std::vector<float> pendiente, comienzo;
        float ganancia = 1, objetivo = 1, paso = 0;
        double tramo_suma2 = 0, tramo_entrada_suma2 = 0;
        float tramo_pico = 0, tramo_entrada_pico = 0;
        std::size_t deuda = 0;  ///< lo que se rellenó y hay que descontar cuando llegue
        std::uint64_t rellenadas = 0;
        double suma2 = 0;
        float pico = 0;
    };
    std::vector<Fuente> fuentes_;
    std::uint64_t escritas_ = 0, saturadas_ = 0;
    std::uint64_t tramo_muestras_ = 0, saturadas_contadas_ = 0;
    bool alineada_ = false;
};

}  // namespace taqui::audio
