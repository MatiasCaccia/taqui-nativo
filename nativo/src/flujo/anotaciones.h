// `workflow.json` versión 2: cada etapa anota una clave, hecha con lo que entra, y las huellas de lo que dejó.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "flujo/errores.h"

namespace taqui::flujo {

/// El `workflow.json` que haya, o nulo si no hay. Uno ilegible es un objeto vacío.
nlohmann::json anotado(const std::filesystem::path& reunion);

/// El estado de una reunión propia, nuevo si no hay. Lanza si no se entiende o es de la app en Python.
nlohmann::json leer_estado(const std::filesystem::path& reunion);

/// Lo publica con la hora de ahora.
void publicar_estado(const std::filesystem::path& reunion, nlohmann::json& estado);

std::string huella_de(const std::filesystem::path& reunion, const std::string& nombre);

/// La etapa está anotada con esa clave y sus archivos siguen como los dejó.
bool integra(const std::filesystem::path& reunion, const nlohmann::json& estado, const char* etapa,
             const std::string& clave);

/// Anota la etapa con las huellas de `archivos`, que tienen que existir. No publica.
void anotar_etapa(const std::filesystem::path& reunion, nlohmann::json& estado, const char* etapa,
                  const std::string& clave, const std::vector<std::string>& archivos);

std::string clave_de(const nlohmann::json& entradas);
std::string clave_de_voces(const std::filesystem::path& reunion);
std::string clave_de_transcripcion(const std::filesystem::path& reunion);
std::string clave_de_asociacion(const std::filesystem::path& reunion);

/// Las cuatro etapas siguen vigentes y `transcription.json` cumple el contrato.
bool completada(const std::filesystem::path& reunion, const nlohmann::json& estado);

}  // namespace taqui::flujo
