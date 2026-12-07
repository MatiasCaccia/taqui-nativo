// Las mediciones y las pruebas del reporte de una grabación, como src/captura/captura.py. Sin dispositivos.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace taqui::audio {

inline constexpr double tono_hz = 1000.0, tono_s = 0.5, tono_a_los_s = 1.0;

/// Segundo en que aparece el tono de prueba en una señal mono de 16 kHz, mirando hasta `hasta_s`: los primeros 100 ms
/// seguidos con más de la mitad de la energía en 1 kHz y nivel sobre −60 dBFS.
std::optional<double> inicio_del_tono(const std::vector<float>& muestras, double hasta_s);

/// Fracción de muestras no nulas en la parte central del tono. Un tono continuo da cerca de 1; los huecos la bajan.
double continuidad_del_tono(const std::vector<float>& muestras, std::uint32_t hz, double inicio_s);

/// Los niveles del último tramo grabado, lineales: micrófono y sistema.
struct Niveles {
    double segundos = 0;                                      ///< cuánto va grabado
    double rms[2] = {0, 0}, pico[2] = {0, 0};                 ///< lo que quedó grabado de cada fuente, con su volumen
    double entrada_rms[2] = {0, 0}, entrada_pico[2] = {0, 0};  ///< lo que llegó de cada fuente, antes del volumen
    std::uint64_t saturadas = 0;                              ///< muestras de la mezcla que hubo que recortar
};

/// Lo que se midió de una fuente, antes de cualquier ganancia.
struct FuenteMedida {
    std::string nombre, dispositivo;  ///< `nombre` es «mic» o «sistema»
    std::uint32_t hz = 48000;         ///< frecuencia a la que se capturó
    std::uint64_t cuadros = 0, desbordes = 0;
    std::uint64_t rellenos = 0;       ///< cuadros de silencio puestos en su lugar mientras faltaba
    double reloj_s = 0, desfase_s = 0;  ///< cuánto duró según el reloj y cuánto después de la primera arrancó
    double rms = 0, pico = 0;           ///< lineales
};

struct TonoMedido {
    double enviado_s = 0;
    std::optional<double> en_sistema_s, en_mic_s;
    double continuidad = 0;
};

nlohmann::json informe_de_fuente(const FuenteMedida& fuente);

/// Las cuatro pruebas del reporte y, con tono, la quinta. `muestras` y `saturadas` son las del WAV que quedó.
nlohmann::json pruebas_de_captura(const std::vector<FuenteMedida>& fuentes, double duracion_s, double umbral_dbfs,
                                  std::uint64_t muestras, std::uint64_t saturadas,
                                  const std::optional<TonoMedido>& tono = std::nullopt);

}  // namespace taqui::audio
