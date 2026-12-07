// Qué escuchar de cada voz para reconocerla, como en src/asociacion/fragmentos.py.
#pragma once

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "nucleo/tiempos.h"
#include "nucleo/turnos.h"

namespace taqui::nucleo {

struct Fragmento {
    Intervalo intervalo;          ///< de 15 s como máximo
    std::string texto;            ///< tomado literalmente de `asr.json`
    bool superpuesto = false;     ///< la voz nunca habla sola: se oye otra
    bool texto_incierto = false;  ///< algún segmento no permite saber qué parte del texto cae acá
};

enum class Origen { candidatos, tramo_solo_mas_largo, turno_mas_largo };

struct Voz {
    std::string etiqueta;
    Ms tiempo_habla = 0;
    Origen origen = Origen::candidatos;
    std::vector<Fragmento> fragmentos;  ///< nunca vacío; del tramo más largo al más corto
};

/// Los tramos máximos en que cada voz es la única que habla.
std::map<std::string, std::vector<Intervalo>> tramos_solos(const Turnos& turnos);

/// Las voces de la reunión con sus fragmentos, de la que más habla a la que menos (a igualdad, por etiqueta).
/// `asr` y `diarizacion` ya tienen que haber pasado `asociar`.
std::vector<Voz> voces(const nlohmann::json& asr, const nlohmann::json& diarizacion, double duracion_s);

}  // namespace taqui::nucleo
