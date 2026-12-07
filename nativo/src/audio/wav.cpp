// Lectura de WAV como la del módulo `wave` de Python, y escritura con su misma cabecera.
#include "audio/wav.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <io.h>
#include <share.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include "audio/rutas.h"

namespace taqui::audio {
namespace {

namespace fs = std::filesystem;

struct Cabecera {
    std::uint32_t canales = 0, hz = 0, bytes_por_muestra = 0;
    std::uint64_t inicio_datos = 0, bytes_datos = 0;
};

std::uint32_t entero(const char* bytes, int cuantos) {
    std::uint32_t valor = 0;
    for (int i = cuantos - 1; i >= 0; --i) valor = (valor << 8) | static_cast<unsigned char>(bytes[i]);
    return valor;
}

Cabecera leer_cabecera(std::ifstream& archivo, const fs::path& ruta) {
    const auto ilegible = [&](const std::string& motivo) {
        return ErrorAudio(en_utf8(ruta) + ": no es un WAV PCM16 legible (" + motivo + ").");
    };
    std::array<char, 40> b{};
    if (!archivo.read(b.data(), 12) || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0)
        throw ilegible("no empieza como un RIFF/WAVE");
    Cabecera cabecera;
    bool con_formato = false;
    while (archivo.read(b.data(), 8)) {
        const std::string id(b.data(), 4);
        const std::uint32_t largo = entero(b.data() + 4, 4);
        const auto inicio = static_cast<std::uint64_t>(archivo.tellg());
        if (id == "data") {
            if (!con_formato) throw ilegible("los datos vienen antes que el formato");
            cabecera.inicio_datos = inicio;
            cabecera.bytes_datos = largo;
            return cabecera;
        }
        if (id == "fmt ") {
            const std::uint32_t leidos = std::min<std::uint32_t>(largo, static_cast<std::uint32_t>(b.size()));
            if (largo < 16 || !archivo.read(b.data(), leidos)) throw ilegible("formato incompleto");
            std::uint32_t tipo = entero(b.data(), 2);
            if (tipo == 0xFFFE && leidos >= 26) tipo = entero(b.data() + 24, 2);  // formato extensible
            if (tipo != 1) throw ilegible("formato " + std::to_string(tipo) + ", no es PCM");
            cabecera.canales = entero(b.data() + 2, 2);
            cabecera.hz = entero(b.data() + 4, 4);
            cabecera.bytes_por_muestra = (entero(b.data() + 14, 2) + 7) / 8;
            if (cabecera.canales == 0 || cabecera.bytes_por_muestra == 0) throw ilegible("formato sin canales o sin bits");
            con_formato = true;
        }
        archivo.seekg(static_cast<std::streamoff>(inicio + largo + (largo & 1)));
    }
    throw ilegible("sin datos de audio");
}

struct Pcm {
    std::uint64_t inicio, muestras;
};

Pcm comprobar(std::ifstream& archivo, const fs::path& ruta) {
    if (!archivo) throw ErrorAudio(en_utf8(ruta) + ": no existe o no se puede abrir.");
    const Cabecera c = leer_cabecera(archivo, ruta);
    std::string problemas;
    const auto problema = [&](const std::string& texto) { problemas += (problemas.empty() ? "" : "; ") + texto; };
    if (c.hz != frecuencia_hz) problema("frecuencia " + std::to_string(c.hz) + " Hz (se espera 16000 Hz)");
    if (c.canales != 1) problema(std::to_string(c.canales) + " canales (se espera 1, mono)");
    if (c.bytes_por_muestra != 2)
        problema(std::to_string(c.bytes_por_muestra * 8) + " bits por muestra (se espera 16, PCM16)");
    if (!problemas.empty()) throw ErrorAudio(en_utf8(ruta) + ": se requiere WAV PCM16 mono a 16000 Hz: " + problemas);
    const std::uint64_t muestras = c.bytes_datos / 2;
    if (muestras == 0) throw ErrorAudio(en_utf8(ruta) + ": audio sin muestras (no tiene muestras).");
    std::error_code error;
    const std::uint64_t tamano = fs::file_size(ruta, error);
    if (error || tamano < c.inicio_datos + muestras * 2) throw ErrorAudio(en_utf8(ruta) + ": datos PCM truncados.");
    return {c.inicio_datos, muestras};
}

void escribir(std::ofstream& destino, std::uint32_t valor, int bytes) {
    for (int i = 0; i < bytes; ++i) destino.put(static_cast<char>((valor >> (8 * i)) & 0xFF));
}

/// La misma cabecera que escribe el módulo `wave` de Python.
void escribir_cabecera(std::ofstream& salida, std::uint32_t bytes) {
    salida << "RIFF";
    escribir(salida, 36 + bytes, 4);
    salida << "WAVEfmt ";
    escribir(salida, 16, 4);
    escribir(salida, 1, 2);  // PCM
    escribir(salida, 1, 2);  // mono
    escribir(salida, frecuencia_hz, 4);
    escribir(salida, frecuencia_hz * 2, 4);
    escribir(salida, 2, 2);
    escribir(salida, 16, 2);
    salida << "data";
    escribir(salida, bytes, 4);
}

void copiar(std::ifstream& entrada, const fs::path& origen, std::uint64_t inicio, std::uint64_t muestras,
            std::ofstream& salida) {
    entrada.seekg(static_cast<std::streamoff>(inicio));
    std::vector<char> bloque(1 << 17);
    for (std::uint64_t quedan = muestras * 2; quedan > 0;) {
        const auto pedido = static_cast<std::streamsize>(std::min<std::uint64_t>(quedan, bloque.size()));
        if (!entrada.read(bloque.data(), pedido)) throw ErrorAudio(en_utf8(origen) + ": datos PCM truncados.");
        salida.write(bloque.data(), pedido);
        quedan -= static_cast<std::uint64_t>(pedido);
    }
}

void cerrar(std::ofstream& salida, const fs::path& destino) {
    salida.close();
    if (!salida) throw ErrorAudio("No se pudo escribir " + en_utf8(destino.filename()) + ".");
}

}  // namespace

std::uint64_t verificar_wav(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return comprobar(archivo, ruta).muestras;
}

std::vector<float> leer_tramo(const fs::path& ruta, std::uint64_t desde, std::uint64_t cuantas) {
    std::ifstream archivo(ruta, std::ios::binary);
    const Pcm pcm = comprobar(archivo, ruta);
    if (desde >= pcm.muestras) return {};
    const std::uint64_t pedidas = std::min(cuantas, pcm.muestras - desde);
    std::vector<char> bytes(static_cast<std::size_t>(pedidas * 2));
    archivo.seekg(static_cast<std::streamoff>(pcm.inicio + desde * 2));
    if (!archivo.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        throw ErrorAudio(en_utf8(ruta) + ": datos PCM truncados.");
    std::vector<float> muestras(static_cast<std::size_t>(pedidas));
    for (std::size_t i = 0; i < muestras.size(); ++i)
        muestras[i] = static_cast<float>(static_cast<std::int16_t>(entero(bytes.data() + 2 * i, 2))) / 32768.0F;
    return muestras;
}

std::vector<float> leer_muestras(const fs::path& ruta) {
    return leer_tramo(ruta, 0, std::numeric_limits<std::uint64_t>::max());
}

void unir_wavs(const std::vector<fs::path>& partes, const fs::path& destino) {
    std::uint64_t bytes = 0;
    for (const auto& parte : partes) bytes += verificar_wav(parte) * 2;
    if (bytes > std::numeric_limits<std::uint32_t>::max() - 36)
        throw ErrorAudio("El audio unido no entra en un WAV (más de 37 horas).");
    const auto total = static_cast<std::uint32_t>(bytes);

    std::ofstream salida(destino, std::ios::binary | std::ios::trunc);
    escribir_cabecera(salida, total);
    for (const auto& parte : partes) {
        std::ifstream entrada(parte, std::ios::binary);
        const Pcm pcm = comprobar(entrada, parte);
        copiar(entrada, parte, pcm.inicio, pcm.muestras, salida);
    }
    cerrar(salida, destino);
}

void recortar_wav(const fs::path& origen, std::uint64_t desde, std::uint64_t cuantas, const fs::path& destino) {
    std::ifstream entrada(origen, std::ios::binary);
    const Pcm pcm = comprobar(entrada, origen);
    desde = std::min(desde, pcm.muestras);
    cuantas = std::min(cuantas, pcm.muestras - desde);
    std::ofstream salida(destino, std::ios::binary | std::ios::trunc);
    escribir_cabecera(salida, static_cast<std::uint32_t>(cuantas * 2));
    copiar(entrada, origen, pcm.inicio + desde * 2, cuantas, salida);
    cerrar(salida, destino);
}

EscritorWav::EscritorWav(const fs::path& ruta) {
    std::error_code error;
    if (!fs::exists(ruta, error)) {
#ifdef _WIN32
        archivo_ = _wfsopen(ruta.c_str(), L"wb", _SH_DENYWR);  // con `_wfopen_s` nadie podría leerlo mientras se graba
#else
        archivo_ = std::fopen(ruta.c_str(), "wbx");
#endif
    }
    if (archivo_ == nullptr) throw ErrorAudio("No se pudo crear " + en_utf8(ruta) + ".");
#ifndef _WIN32
    // La marca de que se está escribiendo: se suelta sola si el programa muere. Donde el disco no la admite, se sigue.
    flock(fileno(archivo_), LOCK_EX | LOCK_NB);
#endif
    cabecera();
}

bool se_esta_grabando(const fs::path& ruta) {
#ifdef _WIN32
    static_cast<void>(ruta);
    return false;
#else
    const int fd = open(ruta.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool tomado = flock(fd, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
    close(fd);
    return tomado;
#endif
}

EscritorWav::~EscritorWav() {
    if (archivo_ != nullptr) std::fclose(archivo_);
}

/// Reescribe la cabecera con el largo actual y deja la posición al final.
void EscritorWav::cabecera() {
    const auto bytes = static_cast<std::uint32_t>(muestras_ * 2);
    std::array<unsigned char, 44> b{'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    const auto poner = [&](std::size_t donde, std::uint32_t valor, int cuantos) {
        for (int i = 0; i < cuantos; ++i) b[donde + static_cast<std::size_t>(i)] = static_cast<unsigned char>(valor >> (8 * i));
    };
    poner(4, 36 + bytes, 4);
    poner(16, 16, 4);
    poner(20, 1, 2);
    poner(22, 1, 2);
    poner(24, frecuencia_hz, 4);
    poner(28, frecuencia_hz * 2, 4);
    poner(32, 2, 2);
    poner(34, 16, 2);
    std::memcpy(b.data() + 36, "data", 4);
    poner(40, bytes, 4);
    if (std::fseek(archivo_, 0, SEEK_SET) != 0 || std::fwrite(b.data(), 1, b.size(), archivo_) != b.size() ||
        std::fflush(archivo_) != 0 || std::fseek(archivo_, 0, SEEK_END) != 0)
        throw ErrorAudio("No se pudo escribir el audio.");
}

void EscritorWav::escribir(const std::vector<float>& muestras) {
    if (muestras.empty()) return;
    if ((muestras_ + muestras.size()) * 2 > std::numeric_limits<std::uint32_t>::max() - 36)
        throw ErrorAudio("La grabación no entra en un WAV (más de 37 horas).");
    std::vector<unsigned char> bytes;
    bytes.reserve(muestras.size() * 2);
    for (const float x : muestras) {
        const auto v = static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lrint(std::clamp(x, -1.0F, 1.0F) * 32767.0F)));
        bytes.push_back(static_cast<unsigned char>(v & 0xFF));
        bytes.push_back(static_cast<unsigned char>(v >> 8));
    }
    if (std::fwrite(bytes.data(), 1, bytes.size(), archivo_) != bytes.size() || std::fflush(archivo_) != 0)
        throw ErrorAudio("No se pudo escribir el audio.");
    muestras_ += muestras.size();
    cabecera();
}

void EscritorWav::asegurar() {
#ifdef _WIN32
    const bool bien = std::fflush(archivo_) == 0 && _commit(_fileno(archivo_)) == 0;
#else
    const bool bien = std::fflush(archivo_) == 0 && fsync(fileno(archivo_)) == 0;
#endif
    if (!bien) throw ErrorAudio("No se pudo asentar el audio en el disco.");
}

}  // namespace taqui::audio
