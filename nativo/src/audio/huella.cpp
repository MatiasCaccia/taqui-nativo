#include "audio/huella.h"

#include <fstream>
#include <vector>

#include <picosha2.h>

namespace taqui::audio {

std::string sha256_de(const std::filesystem::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo) throw ErrorAudio("No se pudo abrir " + ruta.filename().string() + ".");
    picosha2::hash256_one_by_one huella;
    std::vector<char> bloque(1 << 20);
    while (archivo) {
        archivo.read(bloque.data(), static_cast<std::streamsize>(bloque.size()));
        huella.process(bloque.begin(), bloque.begin() + static_cast<std::ptrdiff_t>(archivo.gcount()));
    }
    if (archivo.bad()) throw ErrorAudio("No se pudo leer " + ruta.filename().string() + ".");
    huella.finish();
    return picosha2::get_hash_hex_string(huella);
}

std::string sha256_de_bytes(std::string_view bytes) {
    picosha2::hash256_one_by_one huella;
    huella.process(bytes.begin(), bytes.end());
    huella.finish();
    return picosha2::get_hash_hex_string(huella);
}

}  // namespace taqui::audio
