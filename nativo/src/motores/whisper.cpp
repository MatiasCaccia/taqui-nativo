#include "motores/whisper.h"

#include <string>

namespace taqui::motores {
namespace {

constexpr const char* archivo_del_modelo = "ggml-medium.bin";

}  // namespace

const std::vector<Fijado>& fijados_whisper() {
    // De huggingface.co/ggerganov/whisper.cpp, revisión 5359861c739e955e79d9a303bcbc70fb988958b1 (1 533 763 059 bytes).
    static const std::vector<Fijado> fijados{
        {archivo_del_modelo, "6c14d5adee5f86394037b4e4e8b59f1673b6cee10e3cf0b11bbdbee79c156208"}};
    return fijados;
}

std::filesystem::path abrir_whisper(const std::filesystem::path& motores, const std::vector<Fijado>& esperados) {
    return carpeta_verificada(motores, std::string("whisper-") + version_whisper, esperados, "whisper.cpp", "Transcribir") /
           archivo_del_modelo;
}

std::optional<std::size_t> grafica_dedicada(const std::vector<Grafica>& graficas) {
    for (std::size_t i = 0; i < graficas.size(); ++i)
        if (graficas[i].dedicada) return i;
    return std::nullopt;
}

}  // namespace taqui::motores
