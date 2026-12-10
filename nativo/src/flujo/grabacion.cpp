#include "flujo/grabacion.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <string_view>
#include <utility>

#include "flujo/procesamiento.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char* prefijo = "Nivel:";
constexpr const char* nombre_reporte = "captura.json";

/// Exactamente esa cantidad de enteros, cada uno con un espacio delante.
template <std::size_t N>
bool numeros(std::string_view texto, long long (&n)[N]) {
    const char* p = texto.data();
    const char* const fin = p + texto.size();
    for (long long& valor : n) {
        if (p == fin || *p != ' ') return false;
        const auto [sigue, error] = std::from_chars(p + 1, fin, valor);
        if (error != std::errc()) return false;
        p = sigue;
    }
    return p == fin;
}

long long decimas_dbfs(double lineal) {
    return lineal > 1e-6 ? std::llround(200.0 * std::log10(lineal)) : -1200;
}

}  // namespace

json consentimiento(const std::string& confirmado) {
    return {{"aviso_confirmado", true}, {"texto", aviso_de_grabacion}, {"confirmado", confirmado}};
}

std::string linea_de_niveles(const audio::Niveles& n) {
    std::string linea = std::string(prefijo) + " " + std::to_string(std::llround(n.segundos * 1000));
    const auto agregar = [&](long long valor) { linea += " " + std::to_string(valor); };
    for (int i = 0; i < 2; ++i) {
        agregar(decimas_dbfs(n.rms[i]));
        agregar(decimas_dbfs(n.pico[i]));
    }
    for (int i = 0; i < 2; ++i) {
        agregar(decimas_dbfs(n.entrada_rms[i]));
        agregar(decimas_dbfs(n.entrada_pico[i]));
    }
    agregar(static_cast<long long>(n.saturadas));
    return linea;
}

std::optional<NivelesLeidos> entender_niveles(const std::string& linea) {
    if (!linea.starts_with(prefijo)) return std::nullopt;
    long long n[10];
    if (!numeros(std::string_view(linea).substr(std::string_view(prefijo).size()), n)) return std::nullopt;
    NivelesLeidos leidos;
    const auto db = [&](int cual) { return static_cast<double>(n[cual]) / 10.0; };
    leidos.segundos = static_cast<double>(n[0]) / 1000.0;
    for (int i = 0; i < 2; ++i) {
        leidos.rms_dbfs[i] = db(1 + 2 * i);
        leidos.pico_dbfs[i] = db(2 + 2 * i);
        leidos.entrada_rms_dbfs[i] = db(5 + 2 * i);
        leidos.entrada_pico_dbfs[i] = db(6 + 2 * i);
    }
    leidos.saturadas = n[9];
    return leidos;
}

std::string linea_de_orden(const audio::Orden& o) {
    return std::string(o.fuente == 0 ? "mic" : "sistema") + " " + std::to_string(std::llround(o.control.volumen_db * 10)) +
           (o.control.silencio ? " 1" : " 0");
}

std::optional<audio::Orden> entender_orden(const std::string& linea) {
    audio::Orden orden;
    std::string_view resto = linea;
    if (resto.starts_with("mic ")) {
        resto.remove_prefix(3);
    } else if (resto.starts_with("sistema ")) {
        orden.fuente = 1;
        resto.remove_prefix(7);
    } else {
        return std::nullopt;
    }
    long long n[2];
    if (!numeros(resto, n) || (n[1] != 0 && n[1] != 1)) return std::nullopt;
    orden.control = {static_cast<double>(n[0]) / 10.0, n[1] == 1};
    return orden;
}

std::string linea_de_equipos(const std::string& mic, const std::string& sistema) { return "equipos " + mic + "\t" + sistema; }

std::optional<std::array<std::string, 2>> entender_equipos(const std::string& linea) {
    constexpr std::string_view encabezado = "equipos ";
    if (!linea.starts_with(encabezado)) return std::nullopt;
    const std::string resto = linea.substr(encabezado.size());
    const auto tab = resto.find('\t');
    if (tab == std::string::npos || resto.find('\t', tab + 1) != std::string::npos) return std::nullopt;
    std::array<std::string, 2> equipos{resto.substr(0, tab), resto.substr(tab + 1)};
    if (equipos[0].empty() != equipos[1].empty()) return std::nullopt;
    return equipos;
}

std::string linea_de_fuente(std::size_t fuente, const std::string& dispositivo) {
    return std::string("Fuente: ") + (fuente == 0 ? "mic" : "sistema") +
           (dispositivo.empty() ? std::string(" sin dispositivo") : " en " + dispositivo);
}

std::optional<FuenteLeida> entender_fuente(const std::string& linea) {
    std::string_view resto = linea;
    const auto sacar = [&](std::string_view principio) {
        if (!resto.starts_with(principio)) return false;
        resto.remove_prefix(principio.size());
        return true;
    };
    if (!sacar("Fuente: ")) return std::nullopt;
    FuenteLeida leida;
    if (sacar("sistema ")) leida.fuente = 1;
    else if (!sacar("mic ")) return std::nullopt;
    if (resto == "sin dispositivo") return leida;
    if (!sacar("en ") || resto.empty()) return std::nullopt;
    leida.dispositivo = resto;
    return leida;
}

void guardar_en_la_lista(const fs::path& reunion, const fs::path& wav, const fs::path& informe) {
    fs::create_directories(reunion);
    fs::copy_file(informe, reunion / nombre_reporte, fs::copy_options::overwrite_existing);
    importar_sin_procesar(reunion, {wav});
}

std::vector<std::string> avisos_de_captura(const fs::path& reunion) {
    std::ifstream archivo(reunion / nombre_reporte, std::ios::binary);
    if (!archivo) return {};
    const json reporte = json::parse(archivo, nullptr, false);
    std::vector<std::string> avisos;
    if (!reporte.is_object()) return avisos;
    if (const auto estado = reporte.value("estado", json()); estado.is_string() && estado.get<std::string>().starts_with("grabando"))
        avisos.push_back("La grabación se interrumpió antes de terminar: puede faltar el final.");
    if (const auto fuentes = reporte.value("fuentes", json()); fuentes.is_object())
        for (const auto& [clave, como_se_dice] : {std::pair{"mic", "del micrófono"}, std::pair{"sistema", "del sonido del sistema"}}) {
            const auto fuente = fuentes.value(clave, json());
            if (!fuente.is_object()) continue;
            const auto relleno = fuente.value("relleno_s", json());
            if (relleno.is_number() && relleno.get<double>() >= 1)
                avisos.push_back("Durante " + std::to_string(std::llround(relleno.get<double>())) + " s no hubo audio " +
                                 como_se_dice + ": en ese tramo quedó en silencio.");
        }
    if (!reporte.contains("pruebas") || !reporte["pruebas"].is_array()) return avisos;
    for (const auto& p : reporte["pruebas"])
        if (p.is_object() && p.value("ok", json()) == false && p.value("prueba", json()).is_string())
            avisos.push_back("La grabación no pasó la prueba «" + p["prueba"].get<std::string>() +
                             "»: puede faltar parte del audio.");
    return avisos;
}

}  // namespace taqui::flujo
