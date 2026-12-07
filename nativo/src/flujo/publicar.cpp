#include "flujo/publicar.h"

#include <cerrno>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <system_error>

#include "audio/archivos.h"
#include "audio/rutas.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;

/// Deshace lo publicado, del último al primero. Devuelve lo que no se pudo restaurar.
std::string revertir(const std::vector<fs::path>& hechos, const std::map<fs::path, fs::path>& respaldos) {
    std::string notas;
    for (auto it = hechos.rbegin(); it != hechos.rend(); ++it) {
        std::error_code error;
        const auto respaldo = respaldos.find(*it);
        if (respaldo != respaldos.end())
            fs::rename(respaldo->second, *it, error);
        else
            fs::remove(*it, error);
        if (!error) continue;
        notas += "; no se pudo restaurar " + audio::en_utf8(it->filename());
        if (respaldo != respaldos.end()) notas += ", el respaldo queda en " + audio::en_utf8(respaldo->second.filename());
    }
    return notas;
}

void borrar_si_estan(const std::map<fs::path, fs::path>& archivos) {
    for (const auto& [destino, creado] : archivos) {
        std::error_code error;
        fs::remove(creado, error);
    }
}

}  // namespace

void escribir_juntos(const fs::path& carpeta, const std::vector<std::pair<std::string, std::string>>& archivos,
                     const std::vector<std::string>& borrar) {
    std::error_code error;
    fs::create_directories(carpeta, error);
    const std::string marca = std::to_string(std::random_device{}());  // un respaldo que haya quedado nunca se pisa

    std::map<fs::path, fs::path> temporales, respaldos;  // destino → archivo creado
    std::vector<fs::path> destinos, a_borrar;
    bool preparado = true, lleno = false;
    const auto asentar = [&](const fs::path& ruta, const std::string& contenido) {
        if (audio::escribir_asentado(ruta, contenido)) return true;
        lleno = errno == ENOSPC || audio::sin_lugar(carpeta);
        return false;
    };
    for (const auto& [nombre, contenido] : archivos) {
        const fs::path destino = carpeta / audio::desde_utf8(nombre);
        fs::path temporal = destino;
        temporal += ".tmp";
        temporales[destino] = temporal;
        destinos.push_back(destino);
        preparado = preparado && asentar(temporal, contenido);
    }
    for (const auto& nombre : borrar) {
        const fs::path destino = carpeta / audio::desde_utf8(nombre);
        if (fs::is_regular_file(destino, error)) a_borrar.push_back(destino);
    }
    std::vector<fs::path> vigentes = destinos;
    vigentes.insert(vigentes.end(), a_borrar.begin(), a_borrar.end());
    for (const auto& destino : vigentes) {
        if (!preparado || !fs::is_regular_file(destino, error)) continue;
        fs::path respaldo = destino;
        respaldo += "." + marca + ".bak";
        respaldos[destino] = respaldo;
        std::ifstream archivo(destino, std::ios::binary);
        const std::string contenido{std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
        preparado = archivo.good() || archivo.eof();
        preparado = preparado && asentar(respaldo, contenido);
    }
    if (!preparado) {  // lo vigente no se tocó
        borrar_si_estan(temporales);
        borrar_si_estan(respaldos);
        throw ErrorFlujo("No se pudo escribir en " + audio::en_utf8(carpeta) + "." +
                         (lleno ? std::string(" ") + audio::falta_lugar : std::string()));
    }

    std::vector<fs::path> hechos;
    error.clear();
    for (const auto& destino : destinos) {
        fs::rename(temporales[destino], destino, error);
        if (error) break;
        hechos.push_back(destino);
    }
    for (const auto& destino : a_borrar) {
        if (error) break;
        fs::remove(destino, error);
        if (!error) hechos.push_back(destino);
    }
    if (error) {
        const std::string motivo = error.message();
        const std::string notas = revertir(hechos, respaldos);
        borrar_si_estan(temporales);
        if (notas.empty()) borrar_si_estan(respaldos);
        throw ErrorFlujo("No se pudo publicar en " + audio::en_utf8(carpeta) + " (" + motivo + ")" +
                         (notas.empty() ? "; se conservó el resultado anterior." : notas));
    }
    borrar_si_estan(respaldos);
}

}  // namespace taqui::flujo
