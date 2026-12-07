// Las grabaciones que se interrumpieron: cuáles se pueden recuperar y qué se decidió con cada una, como
// src/captura/recuperacion.py. Nunca se tocan el audio ni su reporte.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "flujo/borrado.h"
#include "flujo/errores.h"

namespace taqui::flujo {

/// Una grabación a medias tal como estaba cuando se ofreció.
struct Interrumpida {
    std::filesystem::path wav;
    std::string sha256_audio, sha256_reporte;
    std::string inicio;     ///< la hora que anotó al empezar
    double duracion_s = 0;  ///< lo que quedó escrito
};

/// Las de esa carpeta de grabaciones que se pueden ofrecer: reporte que quedó en «grabando», WAV del mismo nombre que
/// se lee, que nadie está escribiendo y sobre el que no se decidió nada.
std::vector<Interrumpida> consultar_interrumpidas(const std::filesystem::path& carpeta);

/// La grabación de `wav`, si es una de las que se ofrecen; si no, lanza `ErrorFlujo`.
Interrumpida interrumpida_en(const std::filesystem::path& wav);

/// La importa a `reunion`, la anota como grabada por Taquí y deja de ofrecerla. Lanza `ErrorFlujo` si cambió desde que
/// se ofreció.
void recuperar(const Interrumpida& grabacion, const std::filesystem::path& reunion,
               const std::filesystem::path& registro = registro_de_grabaciones());

/// Deja de ofrecerla mientras no cambie, sin cargarla ni borrar nada.
void no_avisar_mas(const Interrumpida& grabacion);

}  // namespace taqui::flujo
