#include "motores/instalacion.h"

#include <cstdlib>
#include <system_error>

#include "audio/errores.h"
#include "audio/huella.h"
#include "audio/rutas.h"

namespace taqui::motores {
namespace {

namespace fs = std::filesystem;

}  // namespace

std::string variable(const char* nombre) {
#ifdef _WIN32
    char* valor = nullptr;
    std::size_t largo = 0;
    if (_dupenv_s(&valor, &largo, nombre) != 0 || valor == nullptr) return {};
    const std::string copia = valor;
    std::free(valor);
    return copia;
#else
    const char* valor = std::getenv(nombre);
    return valor ? valor : "";
#endif
}

fs::path motores_por_defecto() {
    if (const auto puesta = variable("TAQUI_MOTORES"); !puesta.empty()) return audio::desde_utf8(puesta);
#ifdef _WIN32
    return audio::desde_utf8(variable("LOCALAPPDATA")) / "taqui" / "motores";
#else
    const auto datos = variable("XDG_DATA_HOME");
    const fs::path base = datos.empty() ? audio::desde_utf8(variable("HOME")) / ".local" / "share" : audio::desde_utf8(datos);
    return base / "taqui" / "motores";
#endif
}

fs::path carpeta_verificada(const fs::path& motores, const std::string& carpeta, const std::vector<Fijado>& esperados,
                            const std::string& nombre, const std::string& seccion) {
    const fs::path ruta = fs::absolute(motores) / audio::desde_utf8(carpeta);
    const auto problema = [&](const std::string& que) {
        return ErrorMotor("modelo", que + " en " + audio::en_utf8(ruta) + ". Se instala con «taqui --etapa instalar»; ver «" + seccion + "» en nativo/README.md.");
    };
    for (const auto& fijado : esperados) {
        const fs::path archivo = ruta / audio::desde_utf8(fijado.ruta);
        std::error_code error;
        if (!fs::is_regular_file(archivo, error)) throw problema("Falta " + fijado.ruta + " de " + nombre);
        try {
            if (audio::sha256_de(archivo) != fijado.sha256)
                throw problema(fijado.ruta + " de " + nombre + " no es el esperado (SHA-256 distinto)");
        } catch (const audio::ErrorAudio& e) {
            throw problema(e.what());
        }
    }
    return ruta;
}

}  // namespace taqui::motores
