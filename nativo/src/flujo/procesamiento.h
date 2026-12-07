// De los audios a la transcripción, anotando en `workflow.json` lo que ya está hecho.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "flujo/errores.h"

namespace taqui::flujo {

/// El procesamiento se cortó porque se pidió.
struct CorteDeProceso : ErrorFlujo {
    CorteDeProceso() : ErrorFlujo("Cancelado.") {}
};

/// Corre `taqui --etapa <argumentos>` y pasa lo que vaya diciendo. Lanza `ErrorFlujo` si termina mal y
/// `CorteDeProceso` si se pidió cortar.
using CorrerEtapa = std::function<void(const std::vector<std::string>& argumentos,
                                       const std::function<void(const std::string&)>& linea,
                                       const std::function<bool()>& cancelar)>;

/// Cada etapa en un proceso aparte, ejecutando `programa`. Si este proceso muere, el hijo recibe el pedido de terminar.
CorrerEtapa en_otro_proceso(std::filesystem::path programa);

/// El ejecutable que está corriendo.
std::filesystem::path programa_propio();

/// Lo que `procesar` va contando, una línea por vez; la ventana las lee.
struct Novedad {
    enum class Tipo { empieza, ya_estaba, avance, otra };
    Tipo tipo = Tipo::otra;
    std::string etapa;
    int porcentaje = -1;
};

std::string linea_de_inicio(const std::string& etapa);
std::string linea_de_reuso(const std::string& etapa);
std::string linea_de_avance(int porcentaje);
Novedad entender_linea(const std::string& linea);

struct OpcionesProceso {
    std::vector<std::filesystem::path> fuentes;  ///< vacío para retomar una reunión que ya tiene su audio
    std::filesystem::path motores;
    std::string dispositivo = "auto";  ///< auto, cpu o gpu
    std::function<void(const std::string&)> decir;
    std::function<bool()> cancelar;
    CorrerEtapa correr;
};

struct Procesado {
    std::vector<std::string> ejecutadas, reutilizadas;  ///< nombres de etapa, en orden
};

/// Importa, separa voces, transcribe y asocia. Lo que ya esté hecho y siga correspondiendo no se repite.
Procesado procesar(const std::filesystem::path& reunion, const OpcionesProceso& opciones);

/// Solo importa esos audios: la reunión queda en la lista, sin procesar. Un fallo queda anotado y se puede reanudar.
void importar_sin_procesar(const std::filesystem::path& reunion, const std::vector<std::filesystem::path>& fuentes);

/// Lanza `ErrorFlujo` si la carpeta es de una reunión de la app en Python: se lee, pero no se modifica.
void exigir_reunion_propia(const std::filesystem::path& reunion);

/// Para lo que necesita el audio: además de propia, que no se haya borrado con «exportar y borrar».
void exigir_con_audio(const std::filesystem::path& reunion);

/// Vuelve a anotar la asociación después de cambiar los nombres. Sin `workflow.json` no hace nada.
void anotar_asociacion(const std::filesystem::path& reunion);

}  // namespace taqui::flujo
