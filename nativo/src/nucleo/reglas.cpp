#include "nucleo/reglas.h"

#include <cmath>

#include "nucleo/texto.h"

namespace taqui::nucleo::reglas {

using nlohmann::json;

std::optional<double> numero(const json& objeto, const char* clave) {
    const auto it = objeto.find(clave);
    if (it == objeto.end() || !it->is_number()) return std::nullopt;
    const double valor = it->get<double>();
    if (!std::isfinite(valor)) return std::nullopt;
    return valor;
}

bool texto_con_contenido(const json& objeto, const char* clave) {
    const auto it = objeto.find(clave);
    return it != objeto.end() && it->is_string() && !en_blanco(it->get_ref<const std::string&>());
}

std::string escrito(const json& valor) {
    if (valor.is_number_float() && !std::isfinite(valor.get<double>())) return "no finito";
    return valor.dump();
}

std::string escrito(double valor) { return escrito(json(valor)); }

void campos_no_permitidos(const json& objeto, std::initializer_list<std::string_view> permitidos,
                          const std::string& lugar, std::vector<std::string>& violaciones) {
    for (const auto& campo : objeto.items()) {  // las claves salen en orden alfabético
        const std::string& clave = campo.key();
        bool permitido = false;
        for (const auto nombre : permitidos) permitido = permitido || clave == nombre;
        if (!permitido) violaciones.push_back(lugar + ": campo no permitido '" + clave + "'");
    }
}

}  // namespace taqui::nucleo::reglas
