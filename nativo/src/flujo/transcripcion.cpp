// Lo que en la app en Python hacen src/stt/asr_core.py y contrato.py, con whisper.cpp en vez de openai-whisper.
#include "flujo/transcripcion.h"

#include <chrono>
#include <optional>
#include <system_error>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/errores.h"
#include "audio/rutas.h"
#include "audio/wav.h"
#include "flujo/publicar.h"
#include "nucleo/contrato.h"

namespace taqui::flujo {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;

struct Placa {
    std::optional<std::size_t> numero;
    std::string nombre = "cpu";
};

constexpr const char* mas_lento = " Se transcribe en CPU, que tarda bastante más.";
constexpr const char* otra_forma = " Podés correrlo con --dispositivo cpu.";

Placa elegir(const OpcionesTranscripcion& o) {
    if (o.dispositivo == "cpu") return {};
    const auto graficas = o.motor.graficas();
    const auto numero = motores::grafica_dedicada(graficas);
    std::string motivo = "Vulkan no ve ninguna placa de video dedicada.";
    if (numero) {
        const motores::Grafica& g = graficas[*numero];
        if (!g.libre_mib || *g.libre_mib >= motores::memoria_necesaria_mib) return {numero, g.nombre};
        motivo = g.nombre + " tiene " + std::to_string(*g.libre_mib) + " MiB libres y hacen falta unos " +
                 std::to_string(motores::memoria_necesaria_mib) + " MiB: cerrá lo que la esté usando.";
    }
    if (o.dispositivo == "gpu") throw ErrorFlujo("Se pidió la GPU y no se puede usar. " + motivo + otra_forma);
    if (o.avisar) o.avisar(motivo + mas_lento);
    return {};
}

/// Si la placa falla, en modo auto se repite en CPU y `placa` queda diciendo eso.
motores::Decodificacion decodificar(const OpcionesTranscripcion& o, const fs::path& modelo,
                                    const std::vector<float>& muestras, Placa& placa) {
    try {
        return o.motor.decodificar(modelo, muestras, placa.numero, o.avance);
    } catch (const motores::ErrorMotor& e) {
        if (!placa.numero) throw;
        const std::string motivo = "Falló en la placa de video: " + std::string(e.what());
        if (o.dispositivo == "gpu") throw ErrorFlujo(motivo + "\n" + (otra_forma + 1));
        if (o.avisar) o.avisar(motivo + "\n" + (mas_lento + 1));
    }
    placa = {};
    return o.motor.decodificar(modelo, muestras, placa.numero, o.avance);
}

Transcripto intentar(const fs::path& reunion, const OpcionesTranscripcion& o) {
    const auto arranque = std::chrono::steady_clock::now();
    const fs::path wav = fs::absolute(reunion) / "audio.wav";
    const double duracion = static_cast<double>(audio::verificar_wav(wav)) / audio::frecuencia_hz;
    const fs::path modelo = motores::abrir_whisper(o.motores, o.fijados);
    Placa placa = elegir(o);

    const motores::Decodificacion d = decodificar(o, modelo, audio::leer_muestras(wav), placa);
    const ordered_json asr = motores::armar_asr(d.segmentos, d.vocabulario);
    const std::string contenido = asr.dump(2, ' ', false, json::error_handler_t::replace);
    if (const auto violaciones = nucleo::violaciones_asr(json::parse(contenido), duracion); !violaciones.empty())
        throw ErrorFlujo("La transcripción no cumple el contrato: " + violaciones.front());
    escribir_juntos(reunion, {{"asr.json", contenido}});

    Transcripto t{placa.nombre};
    for (const auto& segmento : asr.at("segments")) {
        ++t.segmentos;
        t.palabras += segmento.at("words").size();
    }
    t.tiempo_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - arranque).count();
    return t;
}

}  // namespace

Transcripto transcribir(const fs::path& reunion, const OpcionesTranscripcion& opciones) {
    if (opciones.dispositivo != "auto" && opciones.dispositivo != "cpu" && opciones.dispositivo != "gpu")
        throw ErrorFlujo("Dispositivo desconocido: " + opciones.dispositivo + " (auto, cpu o gpu).");
    std::error_code error;
    if (!fs::is_regular_file(reunion / "audio.wav", error))
        throw ErrorFlujo("La reunión no tiene audio.wav: " + audio::en_utf8(reunion) + ".");
    try {
        return intentar(reunion, opciones);
    } catch (const motores::ErrorMotor& e) {
        throw ErrorFlujo(e.what());
    } catch (const audio::ErrorAudio& e) {
        throw ErrorFlujo(e.what());
    }
}

}  // namespace taqui::flujo
