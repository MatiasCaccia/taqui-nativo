#include "motores/speakrs.h"

#include <charconv>
#include <sstream>
#include <system_error>

#include "audio/rutas.h"
#include "motores/proceso.h"

namespace taqui::motores {
namespace {

namespace fs = std::filesystem;

#ifdef _WIN32
constexpr const char* binario = "speakrs.exe";
#else
constexpr const char* binario = "speakrs";
#endif
constexpr const char* id_archivo = "audio";

bool numero(const std::string& texto, double& valor) {
    const auto [fin, error] = std::from_chars(texto.data(), texto.data() + texto.size(), valor);
    return error == std::errc() && fin == texto.data() + texto.size();
}

/// Las líneas `SPEAKER <id> 1 <inicio> <duración> <NA> <NA> <voz> …`.
std::vector<nucleo::TurnoCrudo> leer_rttm(const std::string& texto) {
    std::vector<nucleo::TurnoCrudo> turnos;
    std::istringstream lineas(texto);
    for (std::string linea; std::getline(lineas, linea);) {
        std::istringstream partes(linea);
        std::vector<std::string> campos;
        for (std::string campo; partes >> campo;) campos.push_back(campo);
        if (campos.empty()) continue;
        double inicio = 0, dura = 0;
        if (campos.size() < 8 || campos[0] != "SPEAKER" || campos[1] != id_archivo || !numero(campos[3], inicio) ||
            !numero(campos[4], dura))
            throw ErrorMotor("ejecucion", "speakrs devolvió una línea que no se entiende: " + ultimo_dicho(linea));
        turnos.push_back({inicio, inicio + dura, campos[7]});
    }
    return turnos;
}

}  // namespace

const std::vector<Fijado>& fijados() {
    static const std::vector<Fijado> lista = {
#include "motores/fijados.inc"
    };
    return lista;
}

Speakrs abrir_speakrs(const fs::path& motores, const std::vector<Fijado>& esperados) {
    const fs::path carpeta = carpeta_verificada(motores, std::string("speakrs-") + version_speakrs, esperados, "speakrs",
                                                "Separar voces");
    return {carpeta / binario, carpeta / "modelos"};
}

std::vector<nucleo::TurnoCrudo> separar(const Speakrs& speakrs, const fs::path& wav, Dispositivo dispositivo,
                                        const std::function<bool()>& cancelar) {
    // Siempre con --model-dir: sin él intentaría descargar. Sin --exclusive: la app guarda los solapamientos.
    const Corrida corrida = correr_programa({audio::en_utf8(speakrs.binario), "diarize", "--mode",
                                    dispositivo == Dispositivo::cuda ? "cuda" : "cpu", "--model-dir",
                                    audio::en_utf8(speakrs.modelos), "--file-id", id_archivo, audio::en_utf8(wav)},
                                   cancelar);
    if (corrida.codigo != 0)
        throw ErrorMotor("ejecucion",
                         "speakrs falló (código " + std::to_string(corrida.codigo) + "): " + ultimo_dicho(corrida.errores));
    return leer_rttm(corrida.salida);
}

}  // namespace taqui::motores
