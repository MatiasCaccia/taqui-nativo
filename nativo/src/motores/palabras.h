// De lo que devuelve el decodificador de Whisper a `asr.json`: las palabras y sus marcas como las calcula
// openai-whisper (MIT), que es lo que usa la app en Python. No depende de whisper.cpp.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "motores/errores.h"

namespace taqui::motores {

struct Token {
    int id;
    std::string texto;   ///< los bytes del token; un carácter puede venir repartido entre varios
    std::int64_t t_dtw;  ///< el **fin** del token según DTW, en centésimas de segundo; negativo si no hay
};

struct SegmentoCrudo {
    std::int64_t inicio_ms, fin_ms;
    std::string texto;
    std::vector<Token> tokens;  ///< incluidos los especiales y las marcas de tiempo
};

struct Vocabulario {
    int fin_de_texto;   ///< los tokens de texto tienen un id menor
    int primera_marca;  ///< el id de la marca de tiempo 0,00; las siguientes van de a 20 ms
};

/// Arma `asr.json`. Cada palabra dura 20 ms como mínimo. Lanza `ErrorMotor` si falta una marca DTW o la marca que
/// cierra un segmento.
nlohmann::ordered_json armar_asr(const std::vector<SegmentoCrudo>& segmentos, Vocabulario vocabulario);

}  // namespace taqui::motores
