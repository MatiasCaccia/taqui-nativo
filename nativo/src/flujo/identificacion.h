// Identificar las voces de una reunión: escuchar un fragmento de cada una y guardar los nombres.
#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "flujo/errores.h"
#include "nucleo/fragmentos.h"

namespace taqui::flujo {

struct Escuchable {
    nucleo::Voz voz;
    std::size_t numero;  ///< cuál de sus fragmentos se escribió, desde 1
    std::filesystem::path archivo;
};

/// Escribe en `salida`, que tiene que estar fuera de la reunión, un WAV por voz con su fragmento número `cual` (desde 1;
/// al pasarse, vuelve a empezar). En la reunión no escribe nada.
std::vector<Escuchable> escribir_fragmentos(const std::filesystem::path& reunion, const std::filesystem::path& salida,
                                            std::size_t cual = 1);

/// Lo que hace falta para pedir los nombres de una reunión.
struct ParaNombrar {
    std::vector<nucleo::Voz> voces;
    bool guardada = false;                        ///< ya se guardaron nombres (o fichas vacías) sobre estas voces
    std::map<std::string, std::string> nombres;   ///< los guardados, por etiqueta
    std::map<std::string, std::size_t> fragmento; ///< el que se estaba mirando de cada voz, desde 1
};

/// Solo lee. Lanza `ErrorFlujo` si la reunión no es propia, no tiene el audio o no tiene lo que hace falta.
ParaNombrar leer_identificacion(const std::filesystem::path& reunion);

/// Como `guardar_nombres`, para una reunión propia: la toma mientras escribe y vuelve a anotar la asociación.
void nombrar_voces(const std::filesystem::path& reunion,
                   const std::optional<std::map<std::string, std::string>>& escritos,
                   const std::map<std::string, std::size_t>& fragmento = {});

/// Vuelve a asociar la reunión y publica `transcription.json`, su meta y `speakers.json`. `escritos` es lo que se
/// escribió por etiqueta; sin él («seguir sin nombres») no queda `speakers.json`. `cual` es el fragmento que se anota,
/// salvo para las voces que tengan el suyo en `fragmento`.
void guardar_nombres(const std::filesystem::path& reunion,
                     const std::optional<std::map<std::string, std::string>>& escritos, std::size_t cual = 1,
                     const std::map<std::string, std::size_t>& fragmento = {});

}  // namespace taqui::flujo
