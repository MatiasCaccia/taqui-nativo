#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "audio/errores.h"

namespace taqui::audio {

inline constexpr std::uint32_t frecuencia_hz = 16000;

/// Cuántas muestras tiene un WAV de 16 kHz, mono y PCM16. Lanza `ErrorAudio` si no es así, si no tiene muestras o si
/// le faltan datos.
std::uint64_t verificar_wav(const std::filesystem::path& ruta);

/// Las muestras de un WAV que pasa `verificar_wav`, entre -1 y 1.
std::vector<float> leer_muestras(const std::filesystem::path& ruta);

/// Hasta `cuantas` muestras a partir de la número `desde`, entre -1 y 1. Vacío si `desde` está pasado el final.
std::vector<float> leer_tramo(const std::filesystem::path& ruta, std::uint64_t desde, std::uint64_t cuantas);

/// Escribe en `destino` las muestras de `partes`, en orden. Cada parte tiene que pasar `verificar_wav`.
void unir_wavs(const std::vector<std::filesystem::path>& partes, const std::filesystem::path& destino);

/// Escribe en `destino` hasta `cuantas` muestras de `origen` a partir de la número `desde`.
void recortar_wav(const std::filesystem::path& origen, std::uint64_t desde, std::uint64_t cuantas,
                  const std::filesystem::path& destino);

/// Hay un `EscritorWav` abierto sobre ese archivo, en este proceso o en otro. En Windows, donde no se graba, falso.
bool se_esta_grabando(const std::filesystem::path& ruta);

/// Un WAV de 16 kHz, mono y PCM16 que se escribe mientras se graba: la cabecera queda al día después de cada tanda, así
/// que si el programa muere el archivo se sigue pudiendo leer hasta lo último escrito.
class EscritorWav {
public:
    explicit EscritorWav(const std::filesystem::path& ruta);  ///< lanza `ErrorAudio` si ya hay algo ahí
    ~EscritorWav();
    EscritorWav(const EscritorWav&) = delete;
    EscritorWav& operator=(const EscritorWav&) = delete;

    void escribir(const std::vector<float>& muestras);  ///< lo que pase de ±1 se recorta
    void asegurar();                                    ///< que quede en el disco aunque se corte la luz
    std::uint64_t muestras() const { return muestras_; }

private:
    void cabecera();
    std::FILE* archivo_ = nullptr;
    std::uint64_t muestras_ = 0;
};

}  // namespace taqui::audio
