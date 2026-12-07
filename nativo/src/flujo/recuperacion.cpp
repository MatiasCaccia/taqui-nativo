#include "flujo/recuperacion.h"

#include <algorithm>
#include <fstream>
#include <optional>
#include <system_error>

#include <nlohmann/json.hpp>

#include "audio/archivos.h"
#include "audio/huella.h"
#include "audio/rutas.h"
#include "audio/wav.h"
#include "flujo/grabacion.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

json leer_json(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return archivo ? json::parse(archivo, nullptr, false) : json(json::value_t::discarded);
}

std::string texto_de(const json& objeto, const char* clave) {
    const auto valor = objeto.find(clave);
    return valor != objeto.end() && valor->is_string() ? valor->get<std::string>() : std::string();
}

fs::path marca_de(const fs::path& wav) { return wav.parent_path() / ("." + audio::en_utf8(wav.filename()) + ".recuperada.json"); }

/// Lo que identifica a la grabación que se ofreció: si cambia, lo decidido deja de valer.
json identidad(const Interrumpida& g) {
    return {{"version", 1}, {"sha256_audio", g.sha256_audio}, {"sha256_reporte", g.sha256_reporte}};
}

json marca(const Interrumpida& g, const char* decision) {
    json m = identidad(g);
    m["version"] = 2;
    m["decision"] = decision;
    return m;
}

std::optional<Interrumpida> verificar(const fs::path& reporte) {
    try {
        if (fs::is_symlink(reporte)) return std::nullopt;
        const json datos = leer_json(reporte);
        if (!datos.is_object() || !texto_de(datos, "estado").starts_with("grabando")) return std::nullopt;
        const fs::path nombre = audio::desde_utf8(texto_de(datos, "archivo"));
        if (nombre.empty() || nombre != nombre.filename() || nombre.extension() != ".wav" || nombre.stem() != reporte.stem())
            return std::nullopt;
        Interrumpida g;
        g.wav = reporte.parent_path() / nombre;
        if (fs::is_symlink(g.wav) || audio::se_esta_grabando(g.wav)) return std::nullopt;
        g.duracion_s = static_cast<double>(audio::verificar_wav(g.wav)) / audio::frecuencia_hz;
        g.inicio = texto_de(datos, "inicio");
        g.sha256_reporte = audio::sha256_de(reporte);
        g.sha256_audio = audio::sha256_de(g.wav);
        return g;
    } catch (const std::runtime_error&) {
        return std::nullopt;
    }
}

bool decidida(const Interrumpida& g) {
    const fs::path ruta = marca_de(g.wav);
    std::error_code error;
    if (fs::is_symlink(ruta, error)) return false;
    const json m = leer_json(ruta);
    // La primera versión de la app en Python solo marcaba las aceptadas, sin decirlo.
    return m == identidad(g) || m == marca(g, "aceptada") || m == marca(g, "omitida");
}

/// La misma grabación, mirada de nuevo: si cambió, no se decide sobre ella.
void exigir_igual(const Interrumpida& g) {
    const auto ahora = verificar(fs::path(g.wav).replace_extension(".json"));
    if (!ahora || ahora->sha256_audio != g.sha256_audio || ahora->sha256_reporte != g.sha256_reporte)
        throw ErrorFlujo("La grabación o su reporte cambiaron desde que se ofreció la recuperación.");
}

void anotar(const Interrumpida& g, const char* decision) {
    const fs::path ruta = marca_de(g.wav), temporal = fs::path(ruta) += ".tmp";
    std::error_code error;
    if (audio::escribir_asentado(temporal, marca(g, decision).dump(2) + "\n")) fs::rename(temporal, ruta, error);
    else error = std::make_error_code(std::errc::io_error);
    if (!error) return;
    fs::remove(temporal, error);
    throw ErrorFlujo("No se pudo escribir " + audio::en_utf8(ruta) + ".");
}

}  // namespace

std::vector<Interrumpida> consultar_interrumpidas(const fs::path& carpeta) {
    std::vector<Interrumpida> hay;
    std::error_code error;
    for (fs::directory_iterator i(carpeta, error), fin; !error && i != fin; i.increment(error)) {
        const fs::path& ruta = i->path();
        if (ruta.extension() != ".json" || audio::en_utf8(ruta.filename()).starts_with(".")) continue;
        if (auto g = verificar(ruta); g && !decidida(*g)) hay.push_back(std::move(*g));
    }
    std::sort(hay.begin(), hay.end(), [](const Interrumpida& a, const Interrumpida& b) { return a.wav < b.wav; });
    return hay;
}

Interrumpida interrumpida_en(const fs::path& wav) {
    auto g = verificar(fs::path(wav).replace_extension(".json"));
    if (!g || g->wav.filename() != wav.filename() || decidida(*g))
        throw ErrorFlujo(audio::en_utf8(wav) + " no es una grabación interrumpida que se pueda recuperar.");
    return *g;
}

void recuperar(const Interrumpida& g, const fs::path& reunion, const fs::path& registro) {
    exigir_igual(g);
    registrar_grabacion(registro, g.wav, g.sha256_audio);
    try {
        guardar_en_la_lista(reunion, g.wav, fs::path(g.wav).replace_extension(".json"));
    } catch (const std::runtime_error&) {
        if (fs::exists(reunion / "workflow.json")) anotar(g, "aceptada");  // quedó en la lista, para reintentar
        throw;
    }
    anotar(g, "aceptada");
}

void no_avisar_mas(const Interrumpida& g) {
    exigir_igual(g);
    anotar(g, "omitida");
}

}  // namespace taqui::flujo
