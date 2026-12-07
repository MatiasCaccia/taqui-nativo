#include "nucleo/nombres.h"

#include <algorithm>

#include "nucleo/texto.h"

namespace taqui::nucleo {

std::optional<std::string> normalizar_nombre(std::string_view escrito) {
    std::u32string limpio;
    bool pendiente = false;  // hubo espacios después de la última letra copiada
    for (const char32_t c : a_caracteres(escrito)) {
        if (es_espacio(c)) {
            pendiente = !limpio.empty();
            continue;
        }
        if (pendiente) limpio += U' ';
        pendiente = false;
        limpio += c;
    }
    if (limpio.empty()) return std::nullopt;
    return a_utf8(limpio);
}

Nombres unificar_nombres(const std::vector<std::string>& orden, const std::map<std::string, std::string>& escritos) {
    std::map<std::u32string, std::string> formas;
    Nombres nombres;
    for (const auto& etiqueta : orden) {
        auto& nombre = nombres[etiqueta];
        const auto escrito = escritos.find(etiqueta);
        if (escrito == escritos.end()) continue;
        const auto limpio = normalizar_nombre(escrito->second);
        if (limpio) nombre = formas.emplace(sin_mayusculas(a_caracteres(*limpio)), *limpio).first->second;
    }
    return nombres;
}

std::vector<std::string> sugerencias(const std::vector<std::string>& orden,
                                     const std::map<std::string, std::string>& escritos, const std::string& etiqueta) {
    const Nombres nombres = unificar_nombres(orden, escritos);
    const auto propio = nombres.find(etiqueta);
    const std::u32string prefijo = propio != nombres.end() && propio->second
                                       ? sin_mayusculas(a_caracteres(*normalizar_nombre(escritos.at(etiqueta))))
                                       : std::u32string();
    std::vector<std::string> vistos;
    for (const auto& otra : orden) {
        if (otra == etiqueta) continue;
        const auto& nombre = nombres.at(otra);
        if (!nombre || std::find(vistos.begin(), vistos.end(), *nombre) != vistos.end()) continue;
        if (sin_mayusculas(a_caracteres(*nombre)).starts_with(prefijo)) vistos.push_back(*nombre);
    }
    return vistos;
}

void poner_nombres(nlohmann::json& transcripcion, const Nombres& nombres) {
    const auto nombre_de = [&](const nlohmann::json& voz) -> nlohmann::json {
        if (!voz.is_string()) return nullptr;
        const auto it = nombres.find(voz.get<std::string>());
        return it != nombres.end() && it->second ? nlohmann::json(*it->second) : nlohmann::json(nullptr);
    };
    for (auto& fila : transcripcion.at("segments")) {
        fila["name"] = nombre_de(fila.at("speaker"));
        if (fila.contains("speakers_detected") && fila["speakers_detected"].is_array())
            for (auto& detectado : fila["speakers_detected"]) detectado["name"] = nombre_de(detectado.at("speaker"));
    }
}

}  // namespace taqui::nucleo
