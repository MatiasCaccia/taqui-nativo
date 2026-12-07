// Primero exporta, después anota en `workflow.json` qué va a borrar y recién entonces borra, guardando el avance.
#include "flujo/borrado.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <optional>
#include <system_error>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "audio/rutas.h"
#include "flujo/anotaciones.h"
#include "flujo/bloqueo.h"
#include "flujo/lectura.h"
#include "flujo/procesamiento.h"
#include "flujo/publicar.h"
#include "flujo/reloj.h"
#include "motores/instalacion.h"
#include "nucleo/texto.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char* nombre_audio = "audio.wav";
constexpr const char* nombre_transcripcion = "transcription.json";
constexpr const char* carpeta_fuentes = "fuentes";
constexpr const char* sin_procedencia = "sin procedencia verificable al momento de borrar; se conserva";

fs::path resuelta(const fs::path& ruta) {
    fs::path r = fs::weakly_canonical(fs::absolute(ruta));
    return r.filename().empty() ? r.parent_path() : r;
}

bool dentro_o_igual(const fs::path& ruta, const fs::path& carpeta) {
    const fs::path relativa = ruta.lexically_relative(carpeta);
    return !relativa.empty() && *relativa.begin() != "..";
}

std::string texto_de(const json& objeto, const char* clave) {
    if (!objeto.is_object()) return {};
    const auto it = objeto.find(clave);
    return it != objeto.end() && it->is_string() ? it->get<std::string>() : std::string();
}

/// La app en Python grabó este archivo: su reporte tiene al lado el SHA-256 del WAV y el registro privado de la app lo
/// anota en esta ruta con el mismo contenido. El reporte solo no alcanza: puede copiarse.
bool grabada_por_la_app(const fs::path& wav, const fs::path& registro) {
    const json reporte = [&] {
        std::ifstream archivo(fs::path(wav).replace_extension(".json"), std::ios::binary);
        return json::parse(archivo, nullptr, false);
    }();
    if (texto_de(reporte, "archivo") != audio::en_utf8(wav.filename()) || texto_de(reporte, "estado") != "completa")
        return false;
    const std::string actual = audio::sha256_de(wav);
    if (texto_de(reporte, "sha256_wav") != actual) return false;
    const std::string ruta = audio::en_utf8(resuelta(wav));
    std::ifstream lineas(registro, std::ios::binary);
    for (std::string linea; std::getline(lineas, linea);) {
        const json d = json::parse(linea, nullptr, false);
        if (texto_de(d, "archivo") == ruta && texto_de(d, "sha256") == actual) return true;
    }
    return false;
}

std::string reloj(double segundos) {
    const auto total = static_cast<long long>(std::nearbyint(segundos));
    const long long horas = total / 3600, minutos = total / 60 % 60, resto = total % 60;
    char texto[48];
    if (horas != 0)
        std::snprintf(texto, sizeof texto, "%lld:%02lld:%02lld", horas, minutos, resto);
    else
        std::snprintf(texto, sizeof texto, "%02lld:%02lld", minutos, resto);
    return texto;
}

std::string recortado(const std::string& texto) {
    const auto caracteres = nucleo::a_caracteres(texto);
    std::size_t desde = 0, hasta = caracteres.size();
    while (desde < hasta && nucleo::es_espacio(caracteres[desde])) ++desde;
    while (hasta > desde && nucleo::es_espacio(caracteres[hasta - 1])) --hasta;
    return nucleo::a_utf8(caracteres.substr(desde, hasta - desde));
}

/// Una línea por intervención: marca temporal, nombre (o etiqueta) y texto.
std::string transcripcion_legible(const json& datos) {
    std::string salida;
    for (const auto& s : datos.at("segments")) {
        std::string nombre = texto_de(s, "name");
        if (nombre.empty()) nombre = texto_de(s, "speaker");
        if (nombre.empty()) nombre = "Hablante no identificado";
        const bool ubicada = s.value("start", json()).is_number() && s.value("end", json()).is_number();
        const std::string marca = ubicada ? "[" + reloj(s["start"].get<double>()) + "–" + reloj(s["end"].get<double>()) + "]"
                                          : std::string("[sin ubicación]");
        salida += marca + " " + nombre + ": " + recortado(texto_de(s, "text")) + "\n";
    }
    return salida.empty() ? "\n" : salida;
}

PlanDeBorrado planificar(const fs::path& carpeta, const fs::path& registro) {
    PlanDeBorrado plan;
    plan.a_borrar.push_back({nombre_audio, huella_de(carpeta, nombre_audio)});
    const fs::path copias = carpeta / carpeta_fuentes;
    if (fs::is_directory(copias)) {
        std::vector<fs::path> archivos;
        for (const auto& e : fs::directory_iterator(copias))
            if (e.is_regular_file()) archivos.push_back(e.path());
        std::sort(archivos.begin(), archivos.end());
        for (const auto& a : archivos)
            plan.a_borrar.push_back(
                {std::string(carpeta_fuentes) + "/" + audio::en_utf8(a.filename()), audio::sha256_de(a)});
    }
    std::vector<std::string> vistos;
    const json ingesta = leer_json(carpeta / "ingesta.json");  // con nombre: el bucle no alarga la vida de un temporal
    for (const auto& fuente : ingesta.at("fuentes")) {
        const std::string original = texto_de(fuente, "ruta_original");
        const fs::path ruta = audio::desde_utf8(original);
        if (original.empty() || dentro_o_igual(ruta, copias) ||
            std::find(vistos.begin(), vistos.end(), original) != vistos.end())
            continue;
        vistos.push_back(original);
        if (!fs::is_regular_file(ruta))
            plan.conservados.push_back({original, "no disponible"});
        else if (grabada_por_la_app(ruta, registro))
            plan.a_borrar.push_back({original, audio::sha256_de(ruta)});
        else
            plan.conservados.push_back({original, "archivo cargado o sin procedencia verificable"});
    }
    return plan;
}

json en_json(const std::vector<Audio>& audios) {
    json lista = json::array();
    for (const auto& a : audios) lista.push_back({{"archivo", a.archivo}, {"sha256", a.sha256}});
    return lista;
}

json en_json(const std::vector<Conservado>& conservados) {
    json lista = json::array();
    for (const auto& c : conservados) lista.push_back({{"archivo", c.archivo}, {"motivo", c.motivo}});
    return lista;
}

std::vector<Audio> audios_de(const json& lista) {
    std::vector<Audio> audios;
    for (const auto& a : lista) audios.push_back({a.at("archivo").get<std::string>(), a.at("sha256").get<std::string>()});
    return audios;
}

std::vector<Conservado> conservados_de(const json& lista) {
    std::vector<Conservado> conservados;
    for (const auto& c : lista)
        conservados.push_back({c.at("archivo").get<std::string>(), c.at("motivo").get<std::string>()});
    return conservados;
}

/// La comprobación inmediatamente anterior a borrar: el archivo sigue siendo el anotado. Nada si se puede borrar.
std::optional<std::string> motivo_para_conservar(const fs::path& carpeta, const Audio& a, const fs::path& registro) {
    const fs::path anotada = audio::desde_utf8(a.archivo);
    const bool original = anotada.is_absolute();
    const fs::path ruta = original ? anotada : carpeta / anotada;
    // `workflow.json` se puede editar a mano: lo relativo tiene que ser audio de la reunión.
    if (!original && a.archivo != nombre_audio && !dentro_o_igual(resuelta(ruta), carpeta / carpeta_fuentes))
        return "no es audio de la reunión; se conserva";
    if (!fs::exists(ruta)) return std::nullopt;  // ya no está, por ejemplo borrado antes de un corte
    if (audio::sha256_de(ruta) != a.sha256) return "cambió después de planificar el borrado; se conserva";
    if (original && !grabada_por_la_app(ruta, registro)) return sin_procedencia;
    return std::nullopt;
}

void exigir_completada(const fs::path& carpeta, const json& estado) {
    if (!completada(carpeta, estado))
        throw ErrorFlujo(
            "Solo se puede exportar y borrar el audio de una reunión completada, con su transcripción vigente. Si algo "
            "cambió, volvé a procesarla.");
}

void exigir_reunion(const fs::path& carpeta) {
    if (!fs::is_regular_file(carpeta / "workflow.json"))
        throw ErrorFlujo("Solo se puede exportar y borrar el audio de una reunión completada: " +
                         audio::en_utf8(carpeta) + " no tiene workflow.json.");
    exigir_reunion_propia(carpeta);
}

constexpr const char* ya_borrado = "El audio de esta reunión ya se borró.";

/// Exporta y anota la intención, antes de borrar nada.
void empezar(const fs::path& carpeta, const fs::path& destino, const fs::path& registro, json& estado) {
    exigir_completada(carpeta, estado);
    const std::string nombre = audio::en_utf8(carpeta.filename()) + "-transcripcion.txt";
    const fs::path exportada = destino / audio::desde_utf8(nombre);
    if (fs::exists(exportada)) throw ErrorFlujo("Ya existe " + audio::en_utf8(exportada) + " y no se sobrescribe.");
    const PlanDeBorrado plan = planificar(carpeta, registro);
    escribir_juntos(destino, {{nombre, transcripcion_legible(leer_json(carpeta / nombre_transcripcion))}});
    try {
        estado["audio_borrado"] = {
            {"fecha", ahora_iso()},
            {"exportado", {{audio::en_utf8(exportada), audio::sha256_de(exportada)}}},
            {"resultados", {{nombre_transcripcion, huella_de(carpeta, nombre_transcripcion)}}},
            {"a_borrar", en_json(plan.a_borrar)},
            {"borrados", json::array()},
            {"conservados", en_json(plan.conservados)},
            {"completo", false}};
        publicar_estado(carpeta, estado);
    } catch (const std::runtime_error&) {  // sin la intención anotada no se borra, y la exportación sobra
        std::error_code error;
        fs::remove(exportada, error);
        throw;
    }
}

}  // namespace

void registrar_grabacion(const fs::path& registro, const fs::path& wav, const std::string& sha256) {
    if (registro.has_parent_path()) fs::create_directories(registro.parent_path());
    const json linea = {{"archivo", audio::en_utf8(resuelta(wav))}, {"sha256", sha256}, {"fecha", ahora_iso()}};
    std::ofstream archivo(registro, std::ios::binary | std::ios::app);
    archivo << linea.dump() << '\n';
    if (!archivo.flush()) throw ErrorFlujo("No se pudo anotar la grabación en " + audio::en_utf8(registro) + ".");
}

fs::path registro_de_grabaciones() {
    const std::string explicito = motores::variable("MIA_REGISTRO_GRABACIONES");
    if (!explicito.empty()) return audio::desde_utf8(explicito);
    fs::path base = audio::desde_utf8(motores::variable("XDG_STATE_HOME"));
    if (base.empty()) {
#ifdef _WIN32
        base = audio::desde_utf8(motores::variable("USERPROFILE"));
#else
        base = audio::desde_utf8(motores::variable("HOME"));
#endif
        base = base / ".local" / "state";
    }
    return base / "mia-minutas" / "grabaciones.jsonl";
}

PlanDeBorrado vista_previa_borrado(const fs::path& reunion, const OpcionesBorrado& opciones) {
    const fs::path carpeta = resuelta(reunion);
    exigir_reunion(carpeta);
    const Bloqueo ocupada(carpeta);
    const json estado = leer_estado(carpeta);
    if (!estado.contains("audio_borrado")) {
        exigir_completada(carpeta, estado);
        return planificar(carpeta, opciones.registro);
    }
    const json& registro = estado["audio_borrado"];
    if (registro.value("completo", false)) throw ErrorFlujo(ya_borrado);
    PlanDeBorrado pendiente{{}, conservados_de(registro.at("conservados")), true};
    for (const auto& a : audios_de(registro.at("a_borrar")))
        if (fs::exists(carpeta / audio::desde_utf8(a.archivo))) pendiente.a_borrar.push_back(a);
    return pendiente;
}

Borrado exportar_y_borrar_audio(const fs::path& reunion, const fs::path& destino, const OpcionesBorrado& opciones) {
    const fs::path carpeta = resuelta(reunion), adonde = resuelta(destino);
    // Lo que está dentro de la reunión puede borrarse (por ejemplo, `fuentes/`): la exportación no va ahí.
    if (dentro_o_igual(adonde, carpeta))
        throw ErrorFlujo("La carpeta de exportación no puede estar dentro de la reunión.");
    exigir_reunion(carpeta);
    const Bloqueo ocupada(carpeta);
    json estado = leer_estado(carpeta);
    if (!estado.contains("audio_borrado"))
        empezar(carpeta, adonde, opciones.registro, estado);
    else if (estado["audio_borrado"].value("completo", false))
        throw ErrorFlujo(ya_borrado);

    json& registro = estado["audio_borrado"];
    const auto anotado_en = [&](const char* lista, const std::string& archivo) {
        return std::any_of(registro[lista].begin(), registro[lista].end(),
                           [&](const json& item) { return item.value("archivo", "") == archivo; });
    };
    for (const auto& a : audios_de(registro.at("a_borrar"))) {
        if (anotado_en("borrados", a.archivo) || anotado_en("conservados", a.archivo)) continue;
        if (const auto motivo = motivo_para_conservar(carpeta, a, opciones.registro)) {
            registro["conservados"].push_back({{"archivo", a.archivo}, {"motivo", *motivo}});
        } else {
            opciones.borrar(carpeta / audio::desde_utf8(a.archivo));  // un original es absoluto y reemplaza a la base
            registro["borrados"].push_back({{"archivo", a.archivo}, {"sha256", a.sha256}});
        }
        publicar_estado(carpeta, estado);
    }
    std::error_code error;
    fs::remove(carpeta / carpeta_fuentes, error);  // solo si quedó vacía
    registro["completo"] = true;
    publicar_estado(carpeta, estado);

    Borrado hecho;
    for (const auto& [ruta, huella] : registro.at("exportado").items()) hecho.exportados.push_back(audio::desde_utf8(ruta));
    hecho.borrados = audios_de(registro.at("borrados"));
    hecho.conservados = conservados_de(registro.at("conservados"));
    hecho.completo = true;
    return hecho;
}

}  // namespace taqui::flujo
