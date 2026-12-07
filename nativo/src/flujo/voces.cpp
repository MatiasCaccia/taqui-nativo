// Lo que en la app en Python hacen src/diarizacion/diarizar.py y resultados.py, con speakrs en vez de pyannote.
#include "flujo/voces.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <set>
#include <system_error>

#include <nlohmann/json.hpp>

#include "audio/huella.h"
#include "audio/rutas.h"
#include "audio/wav.h"
#include "flujo/publicar.h"
#include "flujo/reloj.h"
#include "nucleo/contrato.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;
using motores::Dispositivo;

constexpr const char* nombre_json = "diarization.json";
constexpr const char* nombre_meta = "diarization.meta.json";
constexpr const char* nombre_error = "diarization.error.json";
constexpr const char* modelo = "pyannote/speaker-diarization-community-1";

/// Un fallo de la corrida, con la etapa que se anota en `diarization.error.json`.
struct Fallo {
    std::string etapa, mensaje;
};

std::string serializar(const ordered_json& datos) { return datos.dump(2, ' ', false, json::error_handler_t::replace) + "\n"; }

std::string leer(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
}

/// El `run_id` del resultado que hay en la carpeta, si su meta corresponde a su `diarization.json`.
json run_id_vigente(const fs::path& reunion) {
    const std::string contenido = leer(reunion / nombre_json);
    const json meta = json::parse(leer(reunion / nombre_meta), nullptr, false);
    if (contenido.empty() || !meta.is_object() || !meta.contains("diarization_sha256") ||
        meta["diarization_sha256"] != audio::sha256_de_bytes(contenido))
        return nullptr;
    return meta.contains("run_id") ? meta["run_id"] : json(nullptr);
}

std::string nuevo_run_id() {
    char azar[8];
    std::snprintf(azar, sizeof azar, "%06x", std::random_device{}() & 0xFFFFFF);
    return hora_local("%Y%m%dT%H%M%S") + "-" + azar;
}

struct Turnos {
    std::vector<nucleo::TurnoCrudo> turnos;
    std::string dispositivo, motivo_cpu;
};

Turnos con_el_dispositivo(const motores::Speakrs& speakrs, const fs::path& wav, const OpcionesVoces& o) {
    const auto en = [&](Dispositivo d) { return motores::separar(speakrs, wav, d, o.cancelar); };
    if (o.dispositivo == "cpu") return {en(Dispositivo::cpu), "cpu", ""};
    try {
        return {en(Dispositivo::cuda), "cuda", ""};
    } catch (const motores::ErrorMotor& gpu) {
        if (o.dispositivo == "cuda")
            throw Fallo{"dispositivo", std::string("Se pidió la GPU y no se pudo usar. ") + gpu.what() +
                                           "\nPodés correrlo con --dispositivo cpu."};
        if (o.avisar)
            o.avisar(std::string("No se pudo usar la GPU: ") + gpu.what() + "\nSe repite en CPU, que tarda bastante más.");
        try {
            return {en(Dispositivo::cpu), "cpu", gpu.what()};
        } catch (const motores::ErrorMotor& cpu) {
            throw Fallo{cpu.etapa, std::string("Falló en CPU: ") + cpu.what() + "\nAntes había fallado en la GPU: " + gpu.what()};
        }
    }
}

struct Corrida {
    std::string run_id = nuevo_run_id(), inicio = ahora_iso();
    std::chrono::steady_clock::time_point arranque = std::chrono::steady_clock::now();
    double segundos() const {
        const std::chrono::duration<double> d = std::chrono::steady_clock::now() - arranque;
        return std::round(d.count() * 1000.0) / 1000.0;
    }
};

Separacion intentar(const fs::path& reunion, const OpcionesVoces& o, const Corrida& corrida) {
    const fs::path wav = fs::absolute(reunion) / "audio.wav";
    double duracion = 0;
    std::string huella;
    try {
        duracion = static_cast<double>(audio::verificar_wav(wav)) / audio::frecuencia_hz;
        huella = audio::sha256_de(wav);
    } catch (const audio::ErrorAudio& e) {
        throw Fallo{"audio", e.what()};
    }
    const motores::Speakrs speakrs = motores::abrir_speakrs(o.motores, o.fijados);
    const Turnos turnos = con_el_dispositivo(speakrs, wav, o);

    const nucleo::Normalizada n = nucleo::normalizar_turnos(turnos.turnos, duracion);
    const json datos = json::parse(n.diarizacion.dump(-1, ' ', false, json::error_handler_t::replace));
    if (const auto violaciones = nucleo::violaciones_diarizacion(datos, duracion); !violaciones.empty())
        throw Fallo{"contrato", "La salida normalizada no cumple el contrato: " + violaciones.front()};
    std::set<std::string> voces;
    for (const auto& s : datos.at("segments")) voces.insert(s.at("speaker").get<std::string>());

    const std::string contenido = serializar(n.diarizacion);
    Separacion s{turnos.dispositivo, turnos.motivo_cpu, voces.size(), datos.at("segments").size(), corrida.segundos()};
    const ordered_json meta = {
        {"run_id", corrida.run_id},
        {"inicio", corrida.inicio},
        {"audio", {{"ruta", audio::en_utf8(wav)}, {"duracion_s", duracion}, {"sha256", huella}}},
        {"modo_dispositivo", o.dispositivo},
        {"dispositivo", s.dispositivo},
        {"gpu", nullptr},
        {"modelo", modelo},
        {"versiones", {{"speakrs", motores::version_speakrs}, {"modelos", motores::revision_modelos}}},
        {"num_speakers", nullptr},  // speakrs no permite fijarla
        {"tolerancia_fin_s", 0.05},
        {"exceso_fin_max_s", n.exceso_fin_max_s},
        {"hablantes", s.voces},
        {"segmentos", s.intervenciones},
        {"segmentos_corregidos", n.corregidos},
        {"segmentos_descartados", n.descartados},
        {"tiempo_s", s.tiempo_s},
        {"vram_pico_mib", nullptr},
        {"motivo_cpu", s.motivo_cpu.empty() ? ordered_json(nullptr) : ordered_json(s.motivo_cpu)},
        {"diarization_sha256", audio::sha256_de_bytes(contenido)}};
    try {
        escribir_juntos(reunion, {{nombre_json, contenido}, {nombre_meta, serializar(meta)}}, {nombre_error});
    } catch (const ErrorFlujo& e) {
        throw Fallo{"escritura", e.what()};
    }
    return s;
}

/// Anota el fallo sin tocar el resultado anterior. Si ni eso se puede escribir, el fallo se informa igual.
void registrar(const fs::path& reunion, const OpcionesVoces& o, const Corrida& corrida, const Fallo& fallo) {
    try {
        const json anterior = run_id_vigente(reunion);
        const ordered_json datos = {{"run_id", corrida.run_id},
                                    {"inicio", corrida.inicio},
                                    {"etapa", fallo.etapa},
                                    {"tipo", "DiarizacionError"},
                                    {"mensaje", fallo.mensaje},
                                    {"modo_dispositivo", o.dispositivo},
                                    {"resultado_anterior_conservado", !anterior.is_null()},
                                    {"run_id_anterior", anterior}};
        escribir_juntos(reunion, {{nombre_error, serializar(datos)}});
    } catch (const std::runtime_error&) {
    }
}

}  // namespace

Separacion separar_voces(const fs::path& reunion, const OpcionesVoces& opciones) {
    if (opciones.dispositivo != "auto" && opciones.dispositivo != "cpu" && opciones.dispositivo != "cuda")
        throw ErrorFlujo("Dispositivo desconocido: " + opciones.dispositivo + " (auto, cpu o cuda).");
    std::error_code error;
    if (!fs::is_regular_file(reunion / "audio.wav", error))
        throw ErrorFlujo("La reunión no tiene audio.wav: " + audio::en_utf8(reunion) + ".");
    const Corrida corrida;
    Fallo fallo;
    try {
        return intentar(reunion, opciones, corrida);
    } catch (const motores::Cancelado&) {
        throw CorteDeVoces();
    } catch (const Fallo& f) {
        fallo = f;
    } catch (const motores::ErrorMotor& e) {
        fallo = {e.etapa, e.what()};
    } catch (const std::runtime_error& e) {
        fallo = {"ejecucion", e.what()};
    }
    registrar(reunion, opciones, corrida, fallo);
    throw ErrorFlujo(fallo.mensaje);
}

}  // namespace taqui::flujo
