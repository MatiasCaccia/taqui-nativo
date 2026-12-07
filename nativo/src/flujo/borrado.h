// Exportar la transcripción y borrar el audio de una reunión completada, como src/pipeline/borrado.py. Sin minuta:
// «completada» es una `transcription.json` vigente y validada.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "flujo/errores.h"

namespace taqui::flujo {

/// El registro privado de grabaciones de la app en Python (src/captura/registro.py). Solo se lee.
std::filesystem::path registro_de_grabaciones();

/// Anota ahí que Taquí grabó este archivo, con la forma que usa la app en Python: es lo único que habilita a borrar un
/// original.
void registrar_grabacion(const std::filesystem::path& registro, const std::filesystem::path& wav,
                         const std::string& sha256);

struct OpcionesBorrado {
    std::filesystem::path registro = registro_de_grabaciones();
    std::function<void(const std::filesystem::path&)> borrar = [](const std::filesystem::path& ruta) {
        std::filesystem::remove(ruta);
    };
};

struct Audio {
    std::string archivo;  ///< relativo a la reunión, o absoluto si es un original (UTF-8)
    std::string sha256;
};

struct Conservado {
    std::string archivo, motivo;
};

struct PlanDeBorrado {
    std::vector<Audio> a_borrar;
    std::vector<Conservado> conservados;
    bool ya_exportada = false;  ///< un borrado que se cortó: la transcripción está exportada y falta terminar
};

struct Borrado {
    std::vector<std::filesystem::path> exportados;
    std::vector<Audio> borrados;
    std::vector<Conservado> conservados;
    bool completo = false;
};

/// Qué se borraría y qué quedaría, sin tocar nada. Exige lo mismo que borrar.
PlanDeBorrado vista_previa_borrado(const std::filesystem::path& reunion, const OpcionesBorrado& opciones = {});

/// Exporta la transcripción a `destino`, que va fuera de la reunión y no se sobrescribe; anota en `workflow.json` qué va
/// a borrar y recién entonces borra. Si se corta, volver a llamar completa lo que falte. Borra `audio.wav`, las copias
/// de `fuentes/` y el original solo si lo grabó la app, y siempre que cada archivo siga siendo el anotado.
Borrado exportar_y_borrar_audio(const std::filesystem::path& reunion, const std::filesystem::path& destino,
                                const OpcionesBorrado& opciones = {});

}  // namespace taqui::flujo
