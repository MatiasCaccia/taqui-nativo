// Lo que rodea a una grabación pedida desde la ventana: el consentimiento, los niveles que va contando la etapa y cómo
// queda en la lista de reuniones.
#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/captura.h"
#include "audio/medicion.h"
#include "flujo/errores.h"

namespace taqui::flujo {

/// El mismo aviso que muestra la app en Python (src/interfaz/consentimiento.py).
inline constexpr const char* aviso_de_grabacion =
    "Antes de grabar, avisá a todas las personas de la reunión que se va a grabar, para qué y que el audio queda en "
    "esta computadora. Si alguien no está de acuerdo, no grabes.";

/// Lo que queda en el reporte cuando quien graba confirma que avisó.
nlohmann::json consentimiento(const std::string& confirmado);

/// Los niveles como los cuenta la etapa: milisegundos y décimas de dBFS enteras, para no depender del idioma.
std::string linea_de_niveles(const audio::Niveles& niveles);

struct NivelesLeidos {
    double segundos = 0;
    double rms_dbfs[2] = {-120, -120}, pico_dbfs[2] = {-120, -120};                  ///< lo grabado: micrófono y sistema
    double entrada_rms_dbfs[2] = {-120, -120}, entrada_pico_dbfs[2] = {-120, -120};  ///< lo que llega, antes del volumen
    long long saturadas = 0;
};

std::optional<NivelesLeidos> entender_niveles(const std::string& linea);

/// Un cambio del mezclador como se le escribe a la etapa por su entrada: fuente, décimas de dB y silencio.
std::string linea_de_orden(const audio::Orden& orden);

std::optional<audio::Orden> entender_orden(const std::string& linea);

/// Los equipos que se piden en plena grabación, como se le escriben a la etapa por su entrada: micrófono y sistema
/// (ids separados por una tabulación; vacíos los dos es volver a seguir a los predeterminados).
std::string linea_de_equipos(const std::string& mic, const std::string& sistema);

/// Solo vale con los dos o ninguno, como `--mic` y `--sistema`.
std::optional<std::array<std::string, 2>> entender_equipos(const std::string& linea);

/// Con qué quedó una fuente (0 el micrófono, 1 el sistema), como lo cuenta la etapa; vacío es sin ninguno.
std::string linea_de_fuente(std::size_t fuente, const std::string& dispositivo);

struct FuenteLeida {
    std::size_t fuente = 0;
    std::string dispositivo;
};

std::optional<FuenteLeida> entender_fuente(const std::string& linea);

/// Importa la grabación a `reunion`, que queda sin procesar y con el reporte en `captura.json`. Si no se puede
/// importar, la reunión queda como fallida y se puede reintentar.
void guardar_en_la_lista(const std::filesystem::path& reunion, const std::filesystem::path& wav,
                         const std::filesystem::path& informe);

/// Qué avisar de la grabación de una reunión, según su `captura.json`.
std::vector<std::string> avisos_de_captura(const std::filesystem::path& reunion);

}  // namespace taqui::flujo
