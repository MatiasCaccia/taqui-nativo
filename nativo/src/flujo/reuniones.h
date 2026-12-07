#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace taqui::flujo {

/// En qué quedó una reunión, mirando lo que hay en su carpeta.
enum class Estado {
    completada,         ///< tiene una transcripción que se puede leer
    faltan_nombres,     ///< transcripta, esperando que se identifiquen las voces
    sin_transcripcion,  ///< todavía no se procesó
    sin_terminar,       ///< el procesamiento quedó a mitad de camino
    fallida,
    cancelada,
    ilegible,           ///< hay una transcripción que no se puede leer
    sin_audio,          ///< exportada y con el audio borrado: se lee, no se vuelve a procesar
};

struct Reunion {
    std::filesystem::path carpeta;
    std::string nombre;                ///< el del primer audio importado o, si no se sabe, el de la carpeta (UTF-8)
    std::string fecha;                 ///< ISO 8601, vacía si la reunión no la anota
    std::optional<double> duracion_s;  ///< la del audio
    Estado estado;
    bool reanudable = false;  ///< quedó sin terminar y es de las que se pueden seguir procesando acá
    std::string etapa, error;  ///< los que anota `workflow.json`: por dónde iba y por qué falló
    bool nombrable = false;    ///< transcripta, propia y con audio: se le pueden poner nombres
    bool borrable = false;     ///< propia y con audio por borrar: completada, o con un borrado que se cortó
};

/// Las reuniones dentro de `carpeta`, una por subcarpeta con `workflow.json` o `transcription.json`, por nombre de
/// subcarpeta. Solo lee. Vacía si la carpeta no existe.
std::vector<Reunion> listar_reuniones(const std::filesystem::path& carpeta);

}  // namespace taqui::flujo
