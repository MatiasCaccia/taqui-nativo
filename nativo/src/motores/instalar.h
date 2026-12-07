// Poner en su lugar los programas y modelos que no vienen con taqui: bajarlos con SHA-256 verificado o traerlos de una
// carpeta. Un archivo solo aparece con su nombre final después de comprobar que es el esperado.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "motores/errores.h"

namespace taqui::motores {

/// Lo que se baja de un servidor.
struct Descarga {
    std::string url, sha256;
    std::uint64_t bytes = 0;
};

/// Un archivo que tiene que quedar en la carpeta de su motor.
struct Pieza {
    std::string ruta, sha256;  // `ruta` es relativa a la carpeta del motor
    std::uint64_t bytes = 0;
    Descarga descarga;
    std::string miembro;  // si lo que se baja es un .tar.gz: el nombre del archivo que lleva adentro
    bool ejecutable = false;
};

/// Un motor: su carpeta dentro de la de motores y los archivos que necesita.
struct Paquete {
    std::string carpeta, nombre;
    std::vector<Pieza> piezas;
};

/// speakrs con sus modelos y el modelo de Whisper, con las mismas huellas con las que `taqui` los verifica al usarlos.
const std::vector<Paquete>& paquetes_de_taqui();

struct OpcionesInstalacion {
    std::filesystem::path motores;
    /// Una carpeta con los archivos, para no bajar nada. Sirve la misma disposición que la de motores o los archivos
    /// sueltos; también el .tar.gz de speakrs tal como se publica.
    std::filesystem::path desde;
    std::string protocolos = "=https";  // los de `curl --proto`; las pruebas permiten file
    std::function<bool()> cancelar;
    std::function<void(const std::string&)> decir;
};

struct Instalado {
    int puestos = 0, ya_estaban = 0;
};

/// Deja cada pieza en `motores`/carpeta/ruta. Las que ya están y coinciden no se tocan. Si algo no es lo esperado lanza
/// `ErrorMotor` y no queda nada a medias con el nombre final; lo bajado hasta ahí queda como `.parte` y se retoma.
/// Lanza `Cancelado` si `cancelar` devuelve verdadero.
Instalado instalar(const std::vector<Paquete>& paquetes, const OpcionesInstalacion& opciones);

/// Los archivos que faltan o tienen otro tamaño. Barato: no calcula huellas (eso lo hace cada motor al usarse).
std::vector<std::string> faltantes(const std::vector<Paquete>& paquetes, const std::filesystem::path& motores);

}  // namespace taqui::motores
