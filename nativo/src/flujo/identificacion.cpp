// Lo que en la app en Python hacen src/asociacion/etiquetado.py y salida.py.
#include "flujo/identificacion.h"

#include <fstream>
#include <iterator>
#include <set>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "audio/rutas.h"
#include "audio/wav.h"
#include "flujo/bloqueo.h"
#include "flujo/procesamiento.h"
#include "flujo/publicar.h"
#include "flujo/reloj.h"
#include "nucleo/asociacion.h"
#include "nucleo/contrato.h"
#include "nucleo/nombres.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;

constexpr const char* version = "0.4.0";  // la de la asociación, como la anota la app en Python
constexpr const char* reglas[] = {"D1 máxima superposición",
                                  "D2 empates por continuidad",
                                  "D3 huecos de hasta 0,25 s",
                                  "D4 cortes por hablante y segmento de Whisper",
                                  "D5 marcas overlap y ambiguous global y local",
                                  "preservación literal con respaldo de segmento y hablantes detectados"};

struct Entrada {
    json datos;
    std::string huella;
};

Entrada leer_entrada(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo) throw ErrorFlujo("La reunión no tiene " + audio::en_utf8(ruta.filename()) + ".");
    const std::string bytes{std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
    json datos = json::parse(bytes, nullptr, false);
    if (datos.is_discarded()) throw ErrorFlujo(audio::en_utf8(ruta.filename()) + " no es un JSON válido.");
    return {std::move(datos), audio::sha256_de_bytes(bytes)};
}

struct Cargada {
    double duracion_s;
    Entrada asr, diarizacion;
    nucleo::Asociacion asociacion;
    std::vector<nucleo::Voz> voces;
};

/// Lee las entradas de la reunión y vuelve a asociar.
Cargada cargar(const fs::path& reunion) {
    try {
        const double duracion = static_cast<double>(audio::verificar_wav(reunion / "audio.wav")) / audio::frecuencia_hz;
        Entrada diarizacion = leer_entrada(reunion / "diarization.json");
        Entrada asr = leer_entrada(reunion / "asr.json");
        nucleo::Asociacion asociacion = nucleo::asociar(asr.datos, diarizacion.datos, duracion);
        auto voces = nucleo::voces(asr.datos, diarizacion.datos, duracion);
        return {duracion, std::move(asr), std::move(diarizacion), std::move(asociacion), std::move(voces)};
    } catch (const ErrorFlujo&) {
        throw;
    } catch (const std::runtime_error& error) {  // del audio o de un contrato
        throw ErrorFlujo(error.what());
    }
}

const nucleo::Fragmento& fragmento(const nucleo::Voz& voz, std::size_t cual) {
    return voz.fragmentos[(cual - 1) % voz.fragmentos.size()];
}

/// El nombre de archivo para una etiqueta, sin nada que pueda salirse de la carpeta.
std::string para_archivo(const std::string& etiqueta) {
    std::string nombre;
    for (const char c : etiqueta)
        nombre += (std::string_view("/\\:*?\"<>|.").find(c) != std::string_view::npos) ? '_' : c;
    return nombre;
}

std::string serializar(const ordered_json& datos) { return datos.dump(2) + "\n"; }

void exigir(const char* archivo, const std::vector<std::string>& violaciones) {
    if (!violaciones.empty())
        throw ErrorFlujo(std::string(archivo) + " no cumple el contrato: " + violaciones.front());
}

}  // namespace

std::vector<Escuchable> escribir_fragmentos(const fs::path& reunion, const fs::path& salida, std::size_t cual) {
    if (cual == 0) throw ErrorFlujo("Los fragmentos se cuentan desde 1.");
    const Cargada cargada = cargar(reunion);
    const fs::path destino = fs::weakly_canonical(fs::absolute(salida));
    const fs::path relativa = destino.lexically_relative(fs::canonical(reunion));
    if (!relativa.empty() && *relativa.begin() != "..")
        throw ErrorFlujo("Los fragmentos se escriben fuera de la carpeta de la reunión.");
    std::error_code error;
    fs::create_directories(destino, error);
    if (error) throw ErrorFlujo("No se pudo crear " + audio::en_utf8(destino) + ".");

    std::vector<Escuchable> escritos;
    std::set<std::string> usados;
    for (const auto& voz : cargada.voces) {
        std::string nombre = para_archivo(voz.etiqueta);
        while (!usados.insert(nombre).second) nombre += "_";
        const fs::path archivo = destino / audio::desde_utf8(nombre + ".wav");
        const auto& elegido = fragmento(voz, cual);
        constexpr std::uint64_t por_ms = audio::frecuencia_hz / 1000;
        try {
            audio::recortar_wav(reunion / "audio.wav", static_cast<std::uint64_t>(elegido.intervalo.ini) * por_ms,
                                static_cast<std::uint64_t>(elegido.intervalo.fin - elegido.intervalo.ini) * por_ms,
                                archivo);
        } catch (const audio::ErrorAudio& e) {
            throw ErrorFlujo(e.what());
        }
        escritos.push_back({voz, (cual - 1) % voz.fragmentos.size() + 1, archivo});
    }
    return escritos;
}

void guardar_nombres(const fs::path& reunion, const std::optional<std::map<std::string, std::string>>& escritos,
                     std::size_t cual, const std::map<std::string, std::size_t>& de_cada_una) {
    if (cual == 0) throw ErrorFlujo("Los fragmentos se cuentan desde 1.");
    Cargada cargada = cargar(reunion);
    std::vector<std::string> orden;
    std::set<std::string> etiquetas;
    for (const auto& voz : cargada.voces) {
        orden.push_back(voz.etiqueta);
        etiquetas.insert(voz.etiqueta);
    }
    json& transcripcion = cargada.asociacion.transcripcion;
    nucleo::Nombres nombres;
    if (escritos) {
        for (const auto& [etiqueta, nombre] : *escritos) {
            if (etiquetas.count(etiqueta)) continue;
            std::string hay;
            for (const auto& e : etiquetas) hay += (hay.empty() ? "" : ", ") + e;
            throw ErrorFlujo("En esta reunión no está la voz " + etiqueta + ". Las que hay: " + hay + ".");
        }
        nombres = nucleo::unificar_nombres(orden, *escritos);
        nucleo::poner_nombres(transcripcion, nombres);
    }
    exigir("transcription.json",
           nucleo::violaciones_transcripcion(transcripcion, cargada.duracion_s, etiquetas, &cargada.asr.datos));

    std::vector<std::pair<std::string, std::string>> archivos{{"transcription.json", transcripcion.dump(2) + "\n"}};
    if (escritos) {
        json fichas = json::object();
        for (const auto& voz : cargada.voces) {
            const auto propio = de_cada_una.find(voz.etiqueta);
            const auto& visto = fragmento(voz, propio != de_cada_una.end() && propio->second > 0 ? propio->second : cual);
            fichas[voz.etiqueta] = {
                {"name", nombres[voz.etiqueta] ? json(*nombres[voz.etiqueta]) : json(nullptr)},
                {"clip_start", nucleo::segundos(visto.intervalo.ini)},
                {"clip_end", nucleo::segundos(visto.intervalo.fin)}};
        }
        exigir("speakers.json", nucleo::violaciones_speakers(fichas, cargada.duracion_s, etiquetas));
        archivos.emplace_back("speakers.json", fichas.dump(2) + "\n");
    }

    std::string huella_audio;
    try {
        huella_audio = audio::sha256_de(reunion / "audio.wav");
    } catch (const audio::ErrorAudio& e) {
        throw ErrorFlujo(e.what());
    }
    ordered_json huellas = {{"audio.wav", huella_audio},
                            {"diarization.json", cargada.diarizacion.huella},
                            {"asr.json", cargada.asr.huella}};
    for (const auto& [nombre, contenido] : archivos) huellas[nombre] = audio::sha256_de_bytes(contenido);
    const ordered_json meta = {
        {"version", version},
        {"fecha", ahora_iso()},
        {"entradas",
         {{"audio", audio::en_utf8(reunion / "audio.wav")},
          {"diarizacion", audio::en_utf8(reunion / "diarization.json")},
          {"asr", audio::en_utf8(reunion / "asr.json")}}},
        {"duracion_audio_s", cargada.duracion_s},
        {"sha256", huellas},
        {"etiquetado", escritos.has_value()},
        {"umbrales",
         {{"hueco_max_s", 0.25}, {"overlap_min_s", 0.2}, {"segundo_hablante_min", 0.3}, {"propio_min", 0.5}}},
        {"semilla_fragmentos", std::stoull(cargada.diarizacion.huella.substr(0, 16), nullptr, 16)},
        {"reglas", reglas},
        {"recortes_asr", cargada.asociacion.recortes_asr},
        {"conteos", cargada.asociacion.conteos}};
    archivos.emplace_back("transcription.meta.json", serializar(meta));

    escribir_juntos(reunion, archivos,
                    escritos ? std::vector<std::string>{} : std::vector<std::string>{"speakers.json"});
    std::error_code error;
    fs::remove(reunion / "transcription.error.json", error);
}

ParaNombrar leer_identificacion(const fs::path& reunion) {
    exigir_con_audio(reunion);
    Cargada cargada = cargar(reunion);
    ParaNombrar para;
    para.voces = std::move(cargada.voces);
    for (const auto& voz : para.voces) para.fragmento[voz.etiqueta] = 1;
    try {
        if (leer_entrada(reunion / "transcription.meta.json").datos.at("sha256").at("diarization.json") !=
            cargada.diarizacion.huella)
            return para;
        const json fichas = leer_entrada(reunion / "speakers.json").datos;
        for (const auto& voz : para.voces) {
            const auto ficha = fichas.find(voz.etiqueta);
            if (ficha == fichas.end()) continue;
            para.guardada = true;
            if (ficha->at("name").is_string()) para.nombres[voz.etiqueta] = ficha->at("name").get<std::string>();
            for (std::size_t i = 0; i < voz.fragmentos.size(); ++i)
                if (ficha->at("clip_start") == nucleo::segundos(voz.fragmentos[i].intervalo.ini) &&
                    ficha->at("clip_end") == nucleo::segundos(voz.fragmentos[i].intervalo.fin))
                    para.fragmento[voz.etiqueta] = i + 1;
        }
    } catch (const std::exception&) {  // no hay nombres guardados, o no se entienden: se piden de nuevo
    }
    return para;
}

void nombrar_voces(const fs::path& reunion, const std::optional<std::map<std::string, std::string>>& escritos,
                   const std::map<std::string, std::size_t>& de_cada_una) {
    exigir_con_audio(reunion);
    const Bloqueo ocupada(reunion);
    guardar_nombres(reunion, escritos, 1, de_cada_una);
    anotar_asociacion(reunion);
}

}  // namespace taqui::flujo
