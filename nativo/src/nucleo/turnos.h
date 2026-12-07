#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "nucleo/tiempos.h"

namespace taqui::nucleo {

/// Qué decidió el hablante de una palabra: la cobertura (D1), un empate (D2), la cercanía (D3) o nada.
enum class Regla { cobertura, empate, cercania, sin_turno };

/// Qué se le asignó a una palabra.
struct Asignacion {
    std::optional<std::string> voz;
    Regla regla;
};

/// Las marcas D5 de un intervalo atribuido (o no) a un hablante.
struct Marcas {
    bool superpuesta;  ///< `overlap`
    bool ambigua;      ///< `ambiguous`
};

/// Los turnos de `diarization.json` por hablante, unidos cuando se tocan.
class Turnos {
public:
    /// `segmentos` es la lista de un `diarization.json` ya validado.
    explicit Turnos(const nlohmann::json& segmentos);

    /// Milisegundos del intervalo cubiertos por los turnos de `voz`.
    Ms cobertura(const std::string& voz, Intervalo intervalo) const;
    /// Los hablantes con algún turno dentro del intervalo, por orden de etiqueta.
    std::vector<std::string> detectados(Intervalo intervalo) const;
    /// El hablante de una palabra: el que más la cubre (D1) o, si ninguno la toca, el más cercano (D3).
    /// `anterior` es el de la palabra anterior y manda en los empates (D2).
    Asignacion asignar(Intervalo intervalo, const std::optional<std::string>& anterior) const;
    Marcas marcas(Intervalo intervalo, const std::optional<std::string>& voz) const;
    /// Los turnos unidos de cada hablante, en orden.
    const std::map<std::string, std::vector<Intervalo>>& por_voz() const { return por_voz_; }

private:
    /// El turno de un hablante más cercano a un intervalo; entre los que están a igual distancia, el más largo.
    struct Cercania {
        Ms distancia, largo;
    };
    Cercania cercania(const std::string& voz, Intervalo intervalo) const;
    std::string desempatar(const std::vector<std::string>& candidatos, Intervalo intervalo,
                           const std::optional<std::string>& anterior) const;
    /// Milisegundos del intervalo con dos o más hablantes a la vez.
    Ms superpuesto(Intervalo intervalo) const;

    std::map<std::string, std::vector<Intervalo>> por_voz_;
};

}  // namespace taqui::nucleo
