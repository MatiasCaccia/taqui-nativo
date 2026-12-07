#include "oraculo/oraculo.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <ostream>
#include <set>
#include <stdexcept>

namespace taqui::oraculo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr double frecuencia_hz = 16000.0;  // los audios del oráculo son WAV de 16 kHz

struct Opciones {
    fs::path manifiesto, salidas, identicas;
    std::size_t esperados = 0;
    bool control = false;
};

Opciones leer_opciones(const std::vector<std::string>& argumentos) {
    Opciones opciones;
    std::map<std::string, std::string> valores{
        {"--manifiesto", ""}, {"--salidas", ""}, {"--identicas", ""}, {"--esperados", ""}};
    for (std::size_t i = 0; i < argumentos.size(); ++i) {
        if (argumentos[i] == "--control") {
            opciones.control = true;
        } else if (valores.count(argumentos[i]) != 0 && i + 1 < argumentos.size()) {
            valores[argumentos[i]] = argumentos[i + 1];
            ++i;
        } else {
            throw std::runtime_error("argumento desconocido o sin valor: " + argumentos[i]);
        }
    }
    for (const auto& [nombre, valor] : valores)
        if (valor.empty()) throw std::runtime_error("falta el argumento " + nombre);
    opciones.manifiesto = valores["--manifiesto"];
    opciones.salidas = valores["--salidas"];
    opciones.identicas = valores["--identicas"];
    opciones.esperados = std::stoul(valores["--esperados"]);
    return opciones;
}

json leer_json(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo) throw std::runtime_error("no se puede leer " + ruta.string());
    try {
        return json::parse(archivo);
    } catch (const json::parse_error& error) {
        throw std::runtime_error(ruta.string() + ": " + error.what());
    }
}

/// Un identificador por línea; las vacías y las que empiezan con # se ignoran.
std::set<std::string> leer_anotadas(const fs::path& ruta) {
    std::ifstream archivo(ruta);
    if (!archivo) throw std::runtime_error("no se puede leer " + ruta.string());
    std::set<std::string> anotadas;
    for (std::string linea; std::getline(archivo, linea);) {
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        if (!linea.empty() && linea.front() != '#') anotadas.insert(linea);
    }
    return anotadas;
}

std::vector<json> elementos_de_asociacion(const fs::path& manifiesto) {
    const json contenido = leer_json(manifiesto);
    std::vector<json> elementos;
    for (const auto& elemento : contenido.at("contenido").at("elementos"))
        if (elemento.at("fuente") == "figshare") elementos.push_back(elemento);
    return elementos;
}

int comparar(const Opciones& opciones, const Generador& generar, std::ostream& salida) {
    const auto elementos = elementos_de_asociacion(opciones.manifiesto);
    if (elementos.size() != opciones.esperados)
        throw std::runtime_error("se esperaban " + std::to_string(opciones.esperados) + " elementos y hay " +
                                 std::to_string(elementos.size()));

    auto anotadas = leer_anotadas(opciones.identicas);
    std::vector<std::string> sin_anotar, retrocesos;
    std::size_t identicas = 0;
    for (const auto& elemento : elementos) {
        const auto id = elemento.at("id").get<std::string>();
        const fs::path carpeta = opciones.salidas / id;
        const json asr = leer_json(carpeta / "asr.json");
        const json voces = leer_json(carpeta / "diarization.json");
        const json congelada = leer_json(carpeta / "transcription.json");
        const double duracion = elemento.at("cuadros").get<double>() / frecuencia_hz;

        bool igual = false;
        try {
            const json obtenida = opciones.control ? congelada : generar(asr, voces, duracion);
            igual = obtenida == congelada;
            if (!igual)
                salida << id << ": difiere en " << json::diff(congelada, obtenida).at(0).at("path").get<std::string>()
                       << '\n';
        } catch (const std::exception& error) {
            salida << id << ": " << error.what() << '\n';
        }

        const bool estaba = anotadas.erase(id) != 0;
        if (igual) {
            ++identicas;
            if (!estaba) sin_anotar.push_back(id);
        } else if (estaba) {
            retrocesos.push_back(id);
        }
    }
    if (!anotadas.empty())
        throw std::runtime_error("anotado como idéntico pero no está en la muestra: " + *anotadas.begin());

    salida << (opciones.control ? "control: " : "") << "idénticas: " << identicas << " de " << elementos.size() << '\n';
    if (opciones.control) return identicas == elementos.size() ? bien : error_arnes;
    for (const auto& id : sin_anotar) salida << "idéntica y sin anotar: " << id << '\n';
    for (const auto& id : retrocesos) salida << "dejó de ser idéntica: " << id << '\n';
    return retrocesos.empty() ? bien : retroceso;
}

}  // namespace

int ejecutar(const std::vector<std::string>& argumentos, const Generador& generar, std::ostream& salida) {
    try {
        return comparar(leer_opciones(argumentos), generar, salida);
    } catch (const std::exception& error) {
        salida << "no se pudo comparar: " << error.what() << '\n';
        return error_arnes;
    }
}

}  // namespace taqui::oraculo
