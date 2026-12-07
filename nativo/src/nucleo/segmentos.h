#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "nucleo/texto.h"
#include "nucleo/tiempos.h"

namespace taqui::nucleo {

struct Palabra {
    Intervalo intervalo;
    std::u32string texto;
};

/// Un segmento de `asr.json` con los tiempos ya redondeados y recortados al audio.
struct Segmento {
    std::optional<Intervalo> intervalo;
    std::u32string texto;
    std::vector<Palabra> palabras;
    bool palabras_fuera_del_audio = false;
};

/// Cuánto hubo que recortar de `asr.json` para que quepa en el audio.
struct Recortes {
    int segmentos_recortados = 0, intervalos_segmento_descartados = 0;
    int palabras_recortadas = 0, palabras_descartadas = 0;
};

/// Lee un segmento de un `asr.json` que ya cumple su contrato. Si recibe `recortes`, suma lo que recortó.
Segmento normalizar(const nlohmann::json& crudo, double duracion_s, Recortes* recortes = nullptr);

/// Dónde está cada palabra dentro del texto. Nada si las palabras no sirven: no reproducen el texto o alguna quedó
/// fuera del audio.
std::optional<std::vector<Tramo>> alinear(const Segmento& segmento);

/// El intervalo del segmento, salvo que contradiga a las palabras conservadas.
std::optional<Intervalo> intervalo_confiable(const Segmento& segmento);

}  // namespace taqui::nucleo
