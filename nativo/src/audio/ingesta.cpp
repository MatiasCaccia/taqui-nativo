#include "audio/ingesta.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <random>
#include <system_error>

#include <reproc/drain.h>
#include <reproc/reproc.h>

#include "audio/archivos.h"
#include "audio/huella.h"
#include "audio/rutas.h"
#include "audio/wav.h"

namespace taqui::audio {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;

constexpr const char* nombre_audio = "audio.wav";
constexpr const char* nombre_manifiesto = "ingesta.json";

bool dentro_de(const fs::path& ruta, const fs::path& carpeta) {
    const fs::path relativa = ruta.lexically_relative(carpeta);
    return !relativa.empty() && relativa != "." && *relativa.begin() != "..";
}

/// Borra lo que la importación haya creado, si no se confirma.
struct Deshacer {
    std::vector<fs::path> creados;
    bool confirmado = false;
    ~Deshacer() {
        std::error_code error;
        if (!confirmado)
            for (auto it = creados.rbegin(); it != creados.rend(); ++it) fs::remove(*it, error);  // solo carpetas vacías
    }
    void carpeta(const fs::path& ruta) {
        std::vector<fs::path> faltan;
        for (fs::path p = ruta; !p.empty() && !fs::exists(p); p = p.parent_path()) faltan.push_back(p);
        creados.insert(creados.end(), faltan.rbegin(), faltan.rend());
        fs::create_directories(ruta);
    }
};

/// Una carpeta de trabajo dentro de la reunión, que se borra siempre.
struct CarpetaTemporal {
    fs::path ruta;
    explicit CarpetaTemporal(const fs::path& base) {
        std::random_device azar;
        do ruta = base / (".ingesta-" + std::to_string(azar()));
        while (!fs::create_directory(ruta));
    }
    CarpetaTemporal(const CarpetaTemporal&) = delete;
    CarpetaTemporal& operator=(const CarpetaTemporal&) = delete;
    ~CarpetaTemporal() {
        std::error_code error;
        fs::remove_all(ruta, error);
    }
};

/// El final de lo que dijo un programa, sin cortar un carácter por la mitad.
std::string cola(const std::string& texto) {
    std::size_t desde = texto.size() > 1600 ? texto.size() - 1600 : 0;
    while (desde < texto.size() && (static_cast<unsigned char>(texto[desde]) & 0xC0) == 0x80) ++desde;
    return texto.substr(desde);
}

int juntar(REPROC_STREAM, const std::uint8_t* datos, std::size_t largo, void* destino) {
    static_cast<std::string*>(destino)->append(reinterpret_cast<const char*>(datos), largo);
    return 0;
}

/// Convierte `fuente` a WAV de 16 kHz, mono y PCM16, con los mismos argumentos que la app en Python.
void normalizar(const std::string& ffmpeg, const fs::path& fuente, const fs::path& destino) {
    const std::string entrada = en_utf8(fuente), salida = en_utf8(destino), hz = std::to_string(frecuencia_hz);
    const char* argumentos[] = {ffmpeg.c_str(), "-nostdin", "-hide_banner", "-loglevel",  "error", "-y",
                                "-i",           entrada.c_str(), "-vn",      "-ac",       "1",     "-ar",
                                hz.c_str(),     "-c:a",          "pcm_s16le", "-f",       "wav",   salida.c_str(),
                                nullptr};
    const std::unique_ptr<reproc_t, reproc_t* (*)(reproc_t*)> proceso(reproc_new(), reproc_destroy);
    reproc_options opciones{};
    opciones.redirect.in.type = REPROC_REDIRECT_DISCARD;
    opciones.redirect.out.type = REPROC_REDIRECT_DISCARD;
    opciones.redirect.err.type = REPROC_REDIRECT_PIPE;
    const int arranque = reproc_start(proceso.get(), argumentos, opciones);
    if (arranque < 0)
        throw ErrorAudio(std::string("FFmpeg no está instalado o no figura en PATH (") + reproc_strerror(arranque) + ").");
    std::string dicho;
    const int lectura = reproc_drain(proceso.get(), REPROC_SINK_NULL, reproc_sink{juntar, &dicho});
    const int codigo = reproc_wait(proceso.get(), REPROC_INFINITE);
    if (lectura < 0 || codigo != 0) {
        if (sin_lugar(destino.parent_path()))
            throw ErrorAudio(std::string("No se pudo importar ") + en_utf8(fuente.filename()) + ". " + falta_lugar);
        throw ErrorAudio("No se pudo normalizar " + en_utf8(fuente.filename()) + ": " + cola(dicho));
    }
}

/// Escribe el JSON completo en otro archivo, lo asienta en disco y recién ahí lo pone en su lugar.
void publicar_json(const fs::path& ruta, const ordered_json& contenido) {
    fs::path temporal = ruta;
    temporal += ".tmp";
    std::error_code error;
    const bool escrito = escribir_asentado(temporal, contenido.dump(2) + "\n");
    if (escrito) fs::rename(temporal, ruta, error);
    if (!escrito || error) {
        fs::remove(temporal, error);
        throw ErrorAudio("No se pudo escribir " + en_utf8(ruta.filename()) + ".");
    }
}

ordered_json importar(const std::vector<fs::path>& fuentes, const fs::path& reunion, const std::string& ffmpeg) {
    if (fuentes.empty()) throw ErrorAudio("La reunión requiere al menos un archivo de audio.");
    const fs::path carpeta = fs::weakly_canonical(fs::absolute(reunion));
    std::vector<fs::path> originales;
    for (const auto& fuente : fuentes) {
        if (!fs::exists(fuente)) throw ErrorAudio("No existe el archivo " + en_utf8(fuente) + ".");
        originales.push_back(fs::canonical(fuente));
        if (!fs::is_regular_file(originales.back())) throw ErrorAudio("Todas las entradas deben ser archivos.");
        if (originales.back() == carpeta / nombre_audio)
            throw ErrorAudio("audio.wav de salida no puede utilizarse como fuente de esa misma reunión.");
    }

    Deshacer deshacer;
    deshacer.carpeta(carpeta);
    const fs::path copias = carpeta / "fuentes";
    deshacer.carpeta(copias);

    // Una importación matada a medias deja su carpeta de trabajo, con copias del audio.
    std::vector<fs::path> restos;
    for (const auto& entrada : fs::directory_iterator(carpeta))
        if (entrada.is_directory() && en_utf8(entrada.path().filename()).starts_with(".ingesta-"))
            restos.push_back(entrada.path());
    for (const auto& resto : restos) fs::remove_all(resto);

    ordered_json anotadas = ordered_json::array();
    std::uint64_t acumulado = 0;
    {
        const CarpetaTemporal temporal(carpeta);
        std::vector<fs::path> partes;
        for (std::size_t i = 0; i < originales.size(); ++i) {
            const fs::path& original = originales[i];
            const std::string huella = sha256_de(original);
            char numero[24];
            std::snprintf(numero, sizeof numero, "%03zu", i + 1);
            fs::path fuente = original;
            if (!dentro_de(original, carpeta)) {
                fuente = copias / desde_utf8(std::string(numero) + "-" + en_utf8(original.filename()));
                // No destruir una copia que aún puede ser necesaria para recuperar otro orden.
                if (fs::exists(fuente) && sha256_de(fuente) != huella)
                    fuente = copias / desde_utf8(std::string(numero) + "-" + huella + en_utf8(original.extension()));
                const bool estaba = fs::exists(fuente);
                if (!estaba || sha256_de(fuente) != huella) {
                    const fs::path parcial = temporal.ruta / (std::string(numero) + ".fuente");
                    fs::copy_file(original, parcial);
                    if (sha256_de(parcial) != huella)
                        throw ErrorAudio("Cambió el archivo de origen durante la copia: " + en_utf8(original.filename()));
                    fs::rename(parcial, fuente);
                    if (!estaba) deshacer.creados.push_back(fuente);
                }
            }
            const fs::path normalizado = temporal.ruta / (std::string(numero) + ".wav");
            normalizar(ffmpeg, fuente, normalizado);
            if (sha256_de(fuente) != huella)
                throw ErrorAudio("Cambió la fuente durante la normalización: " + en_utf8(original.filename()));
            const std::uint64_t muestras = verificar_wav(normalizado);
            partes.push_back(normalizado);
            anotadas.push_back({{"orden", i + 1},
                                {"fuente", en_utf8_con_barras(fuente.lexically_relative(carpeta))},
                                {"nombre_original", en_utf8(original.filename())},
                                {"ruta_original", en_utf8(original)},
                                {"sha256_fuente", huella},
                                {"muestras", muestras},
                                {"inicio_muestra", acumulado},
                                {"fin_muestra", acumulado + muestras},
                                {"inicio_s", static_cast<double>(acumulado) / frecuencia_hz},
                                {"fin_s", static_cast<double>(acumulado + muestras) / frecuencia_hz}});
            acumulado += muestras;
        }
        const fs::path unido = temporal.ruta / "audio_final.wav";
        unir_wavs(partes, unido);
        if (verificar_wav(unido) != acumulado) throw ErrorAudio("La suma de muestras no coincide con el WAV combinado.");
        fs::rename(unido, carpeta / nombre_audio);
    }
    const ordered_json manifiesto = {{"version", 1},
                                     {"frecuencia_hz", frecuencia_hz},
                                     {"canales", 1},
                                     {"pcm_bits", 16},
                                     {"muestras", acumulado},
                                     {"duracion_s", static_cast<double>(acumulado) / frecuencia_hz},
                                     {"fuentes", anotadas},
                                     {"sha256_audio", sha256_de(carpeta / nombre_audio)}};
    publicar_json(carpeta / nombre_manifiesto, manifiesto);
    deshacer.confirmado = true;
    return manifiesto;
}

const json& campo(const json& objeto, const char* clave) {
    static const json nulo;
    if (!objeto.is_object()) return nulo;
    const auto it = objeto.find(clave);
    return it == objeto.end() ? nulo : *it;
}

}  // namespace

ordered_json ingestar(const std::vector<fs::path>& fuentes, const fs::path& reunion, const std::string& ffmpeg) {
    try {
        return importar(fuentes, reunion, ffmpeg);
    } catch (const ErrorAudio&) {
        throw;
    } catch (const fs::filesystem_error& error) {
        if (error.code() == std::errc::no_space_on_device)
            throw ErrorAudio(std::string("No se pudo importar. ") + falta_lugar);
        throw ErrorAudio(std::string("No se pudo importar: ") + error.what());
    } catch (const std::exception& error) {  // del sistema de archivos, o un nombre que no es UTF-8
        throw ErrorAudio(std::string("No se pudo importar: ") + error.what());
    }
}

json validar_ingesta(const fs::path& reunion) {
    const auto distinto = [] { return ErrorAudio("El manifiesto de ingesta no corresponde al audio."); };
    std::ifstream archivo(reunion / nombre_manifiesto, std::ios::binary);
    const json datos = json::parse(archivo, nullptr, false);
    const json& fuentes = campo(datos, "fuentes");
    if (!fuentes.is_array() || fuentes.empty()) throw ErrorAudio("Manifiesto de ingesta inválido.");
    const std::uint64_t muestras = verificar_wav(reunion / nombre_audio);
    const auto en_segundos = [](std::uint64_t n) { return static_cast<double>(n) / frecuencia_hz; };
    if (campo(datos, "version") != 1 || !campo(datos, "muestras").is_number_integer() ||
        campo(datos, "muestras") != muestras || campo(datos, "duracion_s") != en_segundos(muestras) ||
        campo(datos, "sha256_audio") != sha256_de(reunion / nombre_audio) ||
        campo(datos, "frecuencia_hz") != frecuencia_hz || campo(datos, "canales") != 1 || campo(datos, "pcm_bits") != 16)
        throw distinto();

    const fs::path carpeta = fs::canonical(reunion);
    std::uint64_t acumulado = 0;
    for (std::size_t i = 0; i < fuentes.size(); ++i) {
        const json& fuente = fuentes[i];
        const json& copia = campo(fuente, "fuente");
        if (!copia.is_string()) throw distinto();
        const fs::path relativa = desde_utf8(copia.get<std::string>());
        if (relativa.is_absolute() || !dentro_de(fs::weakly_canonical(carpeta / relativa), carpeta))
            throw ErrorAudio("Copia de fuente fuera de la reunión.");
        const json& huella = campo(fuente, "sha256_fuente");
        if (!huella.is_string() || huella.get_ref<const std::string&>().size() != 64 ||
            huella.get_ref<const std::string&>().find_first_not_of("0123456789abcdef") != std::string::npos)
            throw ErrorAudio("Huella de fuente inválida.");
        const json& n = campo(fuente, "muestras");
        if (!n.is_number_unsigned() || n == 0 || campo(fuente, "orden") != i + 1 ||
            campo(fuente, "inicio_muestra") != acumulado ||
            campo(fuente, "fin_muestra") != acumulado + n.get<std::uint64_t>() ||
            campo(fuente, "inicio_s") != en_segundos(acumulado) ||
            campo(fuente, "fin_s") != en_segundos(acumulado + n.get<std::uint64_t>()))
            throw ErrorAudio("Offsets de ingesta inválidos.");
        acumulado += n.get<std::uint64_t>();
    }
    if (acumulado != muestras) throw ErrorAudio("Suma de muestras de ingesta inválida.");
    return datos;
}

}  // namespace taqui::audio
