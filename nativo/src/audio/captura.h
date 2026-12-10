// Grabar micrófono y sonido del sistema a un WAV que se escribe mientras se graba, con su reporte al lado. En Linux
// con PulseAudio o PipeWire (el monitor de la salida es la fuente del sistema) y en Windows con WASAPI (el sistema es
// el «loopback» de la salida; sus ids llevan el mismo sufijo «.monitor»).
#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/errores.h"
#include "audio/medicion.h"
#include "audio/mezcla.h"

namespace taqui::audio {

struct Dispositivo {
    std::string id, nombre;
    bool entrada = false, predeterminado = false;
};

/// Las salidas y las entradas que hay. Los monitores de las salidas figuran entre las entradas.
std::vector<Dispositivo> dispositivos_de_audio();

/// Un cambio pedido en el mezclador: `fuente` es 0 para el micrófono y 1 para el sistema.
struct Orden {
    std::size_t fuente = 0;
    Control control;
};

struct PedidoDeCaptura {
    std::filesystem::path carpeta;  ///< donde quedan `<fecha y hora>.wav` y `.json`
    std::string mic, sistema;       ///< ids; vacíos los dos: la entrada predeterminada y el monitor de la salida
    std::optional<double> duracion_s;  ///< sin esto, hasta que `cortar` diga que sí
    bool tono = false;                 ///< hace sonar 1 kHz al segundo 1 para comprobar la captura del sistema
    double umbral_dbfs = -60.0;
    std::function<bool()> cortar = [] { return false; };
    std::function<void(const std::string&)> avisar = [](const std::string&) {};
    std::function<std::string(const char*)> hora;  ///< la hora local de ahora con `strftime`
    std::string programa;
    nlohmann::json consentimiento;                ///< lo que confirmó quien graba; nulo si se pidió por la terminal
    std::function<void(const Niveles&)> medir;    ///< unas diez veces por segundo, si está
    std::function<std::vector<Orden>()> ordenes;  ///< los cambios del mezclador desde la vez anterior, si está
    /// Los equipos que se piden en plena grabación (micrófono y sistema; vacíos los dos: seguir a los predeterminados),
    /// si hay un cambio desde la vez anterior. Se mira junto con `ordenes`. La fuente se reabre y el hueco se anota.
    std::function<std::optional<std::array<std::string, 2>>()> equipos;
    /// Con qué quedó cada fuente, si está: al arrancar, cuando cambia y cuando se queda sin ninguno (vacío).
    std::function<void(std::size_t fuente, const std::string& dispositivo)> cambio_de_dispositivo;
    /// Corre en el hilo que maneja los dispositivos, antes de cada vuelta. Para probar que, si ese hilo no vuelve, la
    /// grabación sigue y se puede terminar.
    std::function<void()> al_vigilar;
};

struct Capturado {
    std::filesystem::path wav, informe_en;
    nlohmann::json informe;
};

/// Graba hasta que pase la duración o se pida cortar. Sin dispositivos elegidos sigue a la entrada y a la salida
/// predeterminadas; si una fuente cambia, desaparece o deja de entregar audio, la reabre, pone silencio en el hueco
/// según el reloj y lo anota en `interrupciones`. Si falla después de haber escrito audio, el WAV y su reporte (que
/// queda como «grabando») no se tocan.
Capturado capturar(const PedidoDeCaptura& pedido);

/// Mirar los niveles de lo que se va a grabar, sin grabar nada.
struct PedidoDePrevia {
    std::string mic, sistema;  ///< ids; vacíos los dos: la entrada predeterminada y el monitor de la salida
    std::function<bool()> cortar = [] { return false; };
    std::function<void(const Niveles&)> medir;    ///< unas diez veces por segundo
    std::function<void(std::size_t fuente, const std::string& dispositivo)> abrio;  ///< con qué se abrió cada fuente
};

/// Abre las dos fuentes y cuenta sus niveles hasta que `cortar` diga que sí. No escribe nada; si una fuente no se puede
/// abrir lanza `ErrorAudio`. No sigue a los dispositivos si cambian: para eso, volver a empezar.
void previsualizar(const PedidoDePrevia& pedido);

}  // namespace taqui::audio
