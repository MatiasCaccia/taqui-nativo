#include "motores/instalar.h"

#include <chrono>
#include <map>
#include <system_error>

#include "audio/errores.h"
#include "audio/huella.h"
#include "audio/rutas.h"
#include "motores/instalacion.h"
#include "motores/proceso.h"
#include "motores/speakrs.h"
#include "motores/whisper.h"

namespace taqui::motores {
namespace {

namespace fs = std::filesystem;

constexpr const char* sufijo_parcial = ".parte";
constexpr int curl_sin_retomar = 33;      // el servidor no acepta pedir desde la mitad
constexpr int curl_retomo_mal = 36;       // pedir desde un punto que no existe

struct Contexto {
    const OpcionesInstalacion& o;
    bool cortar() const { return o.cancelar && o.cancelar(); }
    void decir(const std::string& texto) const {
        if (o.decir) o.decir(texto);
    }
};

/// La misma ruta con algo pegado al final del nombre, sin pasar por texto que no sea UTF-8.
fs::path con_sufijo(const fs::path& ruta, const std::string& sufijo) {
    fs::path nueva = ruta;
    nueva += audio::desde_utf8(sufijo);
    return nueva;
}

ErrorMotor problema(const std::string& que) { return ErrorMotor("instalacion", que); }

std::string mib(std::uint64_t bytes) { return std::to_string((bytes + 524288) / 1048576) + " MiB"; }

std::string sha_de(const fs::path& archivo) {
    try {
        return audio::sha256_de(archivo);
    } catch (const audio::ErrorAudio& e) {
        throw problema(e.what());
    }
}

void borrar(const fs::path& ruta) {
    std::error_code error;
    fs::remove(ruta, error);
}

bool coincide(const fs::path& ruta, const std::string& sha256) {
    std::error_code error;
    return fs::is_regular_file(ruta, error) && sha_de(ruta) == sha256;
}

/// El `tar` que abre .tar.gz y .zip. En Windows el de System32 (bsdtar): otro `tar` del PATH, como el de Git, no abre .zip.
std::string programa_tar() {
#ifdef _WIN32
    const std::string raiz = variable("SystemRoot");
    if (!raiz.empty()) {
        const fs::path propio = fs::path(audio::desde_utf8(raiz)) / "System32" / "tar.exe";
        std::error_code error;
        if (fs::is_regular_file(propio, error)) return audio::en_utf8(propio);
    }
#endif
    return "tar";
}

/// Saca `miembro` de un .tar.gz o .zip ya verificado y lo deja en `destino`.
void extraer(const fs::path& paquete, const std::string& miembro, const fs::path& destino, const Contexto& c) {
    const fs::path trabajo = con_sufijo(destino, ".extraido");
    std::error_code error;
    fs::remove_all(trabajo, error);
    fs::create_directories(trabajo);
    try {
        const Corrida corrida = correr_programa({programa_tar(), "-xf", audio::en_utf8(paquete), "-C", audio::en_utf8(trabajo), miembro},
                                                [&] { return c.cortar(); });
        if (corrida.codigo != 0) throw problema("No se pudo abrir " + audio::en_utf8(paquete.filename()) + ": " + ultimo_dicho(corrida.errores));
        const fs::path sacado = trabajo / audio::desde_utf8(miembro);
        if (!fs::is_regular_file(sacado)) throw problema(audio::en_utf8(paquete.filename()) + " no trae " + miembro);
        fs::rename(sacado, destino);
    } catch (...) {
        fs::remove_all(trabajo, error);
        throw;
    }
    fs::remove_all(trabajo, error);
}

/// Baja `descarga` a `parte`. Si había un resto de otra vez, lo retoma. Solo devuelve si lo bajado es lo esperado.
void bajar(const Descarga& descarga, const fs::path& parte, const std::string& nombre, const Contexto& c) {
    for (int intento = 0; intento < 2; ++intento) {
        std::error_code error;
        const bool retoma = intento == 0 && fs::is_regular_file(parte, error) && fs::file_size(parte, error) > 0;
        if (!retoma) borrar(parte);
        std::vector<std::string> argumentos = {"curl", "--fail", "--location", "--silent", "--show-error", "--proto",
                                               c.o.protocolos, "--proto-redir", c.o.protocolos, "--connect-timeout", "30",
                                               "--retry", "3", "--output", audio::en_utf8(parte)};
        if (retoma) argumentos.insert(argumentos.end(), {"--continue-at", "-"});
        argumentos.push_back(descarga.url);

        auto ultimo_aviso = std::chrono::steady_clock::now();
        std::uint64_t dicho = 0;
        const auto avance = [&] {
            if (c.cortar()) return true;
            const auto ahora = std::chrono::steady_clock::now();
            if (descarga.bytes < 4 * 1048576 || ahora - ultimo_aviso < std::chrono::seconds(2)) return false;
            std::error_code e;
            const auto va = fs::file_size(parte, e);
            if (!e && va != dicho) {
                dicho = va;
                ultimo_aviso = ahora;
                c.decir("  " + nombre + ": " + mib(va) + " de " + mib(descarga.bytes));
            }
            return false;
        };
        const Corrida corrida = correr_programa(argumentos, avance);
        if (corrida.codigo != 0) {
            if (retoma && (corrida.codigo == curl_sin_retomar || corrida.codigo == curl_retomo_mal)) continue;
            // Lo bajado hasta acá queda como `.parte`: la próxima vez sigue desde ahí.
            throw problema("No se pudo bajar " + nombre + ": " + ultimo_dicho(corrida.errores));
        }
        if (sha_de(parte) == descarga.sha256) return;
        borrar(parte);
        if (retoma) continue;  // lo retomado no cerró: una vez más desde cero
        throw problema(nombre + " no es el esperado (SHA-256 distinto, no se usa)");
    }
    throw problema(nombre + " no es el esperado (SHA-256 distinto, no se usa)");
}

/// Busca lo que hace falta en la carpeta que se dio y lo copia a `parte`. Devuelve si lo que quedó es el paquete entero.
bool traer(const Paquete& paquete, const Pieza& pieza, const fs::path& parte, const Contexto& c) {
    const fs::path desde = c.o.desde;
    const fs::path ruta = audio::desde_utf8(pieza.ruta);
    struct Candidato {
        fs::path archivo;
        bool paquete;
    };
    std::vector<Candidato> candidatos = {{desde / audio::desde_utf8(paquete.carpeta) / ruta, false},
                                         {desde / ruta, false},
                                         {desde / ruta.filename(), false}};
    if (!pieza.miembro.empty()) {
        const auto url = pieza.descarga.url;
        candidatos.push_back({desde / audio::desde_utf8(url.substr(url.find_last_of('/') + 1)), true});
    }
    bool alterado = false;
    for (const auto& candidato : candidatos) {
        std::error_code error;
        if (!fs::is_regular_file(candidato.archivo, error)) continue;
        if (c.cortar()) throw Cancelado();
        const std::string esperado = candidato.paquete ? pieza.descarga.sha256 : pieza.sha256;
        if (sha_de(candidato.archivo) != esperado) {
            alterado = true;
            continue;
        }
        fs::copy_file(candidato.archivo, parte, fs::copy_options::overwrite_existing);
        return candidato.paquete;
    }
    throw problema(alterado ? pieza.ruta + " de " + paquete.nombre + " no es el esperado en " + audio::en_utf8(desde) + " (SHA-256 distinto, no se usa)"
                            : "No está " + pieza.ruta + " de " + paquete.nombre + " en " + audio::en_utf8(desde));
}

void poner(const Paquete& paquete, const Pieza& pieza, const fs::path& destino, const Contexto& c) {
    const fs::path parte = con_sufijo(destino, sufijo_parcial);
    fs::create_directories(destino.parent_path());
    const bool es_paquete = !pieza.miembro.empty();
    const std::string nombre = audio::en_utf8(audio::desde_utf8(pieza.ruta).filename());
    // Lo que se trae o se baja puede ser el archivo o el .tar.gz o .zip que lo lleva.
    const fs::path del_paquete = con_sufijo(destino, std::string(".paquete") + sufijo_parcial);
    fs::path crudo = es_paquete ? del_paquete : parte;
    bool crudo_es_paquete = es_paquete;
    if (!c.o.desde.empty()) {
        crudo_es_paquete = traer(paquete, pieza, crudo, c);
        if (!crudo_es_paquete && crudo != parte) {  // era el archivo mismo, no el paquete
            fs::rename(crudo, parte);
            crudo = parte;
        }
    } else {
        if (pieza.descarga.url.empty())
            throw problema("Para " + nombre + " no hay descarga en este sistema; usar --desde con una carpeta que lo tenga.");
        c.decir("Bajando " + nombre + (pieza.descarga.bytes ? " (" + mib(pieza.descarga.bytes) + ")" : ""));
        bajar(pieza.descarga, crudo, nombre, c);
    }
    try {
        if (crudo_es_paquete) {
            borrar(parte);
            extraer(crudo, pieza.miembro, parte, c);
            borrar(crudo);
        }
        if (sha_de(parte) != pieza.sha256) throw problema(nombre + " no es el esperado (SHA-256 distinto, no se usa)");
        if (pieza.ejecutable)
            fs::permissions(parte, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read |
                                       fs::perms::others_exec);
        fs::rename(parte, destino);
    } catch (...) {
        borrar(parte);
        if (crudo != parte) borrar(crudo);
        throw;
    }
    if (crudo != parte) borrar(crudo);
}

}  // namespace

Instalado instalar(const std::vector<Paquete>& paquetes, const OpcionesInstalacion& opciones) {
    const Contexto c{opciones};
    Instalado hecho;
    for (const auto& paquete : paquetes)
        for (const auto& pieza : paquete.piezas) {
            if (c.cortar()) throw Cancelado();
            const fs::path destino = fs::absolute(opciones.motores) / audio::desde_utf8(paquete.carpeta) / audio::desde_utf8(pieza.ruta);
            if (coincide(destino, pieza.sha256)) {
                ++hecho.ya_estaban;
                c.decir("Ya está " + pieza.ruta + " de " + paquete.nombre);
                continue;
            }
            poner(paquete, pieza, destino, c);
            ++hecho.puestos;
            c.decir("Listo " + pieza.ruta + " de " + paquete.nombre);
        }
    return hecho;
}

std::vector<std::string> faltantes(const std::vector<Paquete>& paquetes, const fs::path& motores) {
    std::vector<std::string> faltan;
    for (const auto& paquete : paquetes)
        for (const auto& pieza : paquete.piezas) {
            const fs::path archivo = fs::absolute(motores) / audio::desde_utf8(paquete.carpeta) / audio::desde_utf8(pieza.ruta);
            std::error_code error;
            if (!fs::is_regular_file(archivo, error) || fs::file_size(archivo, error) != pieza.bytes)
                faltan.push_back(paquete.carpeta + "/" + pieza.ruta);
        }
    return faltan;
}

namespace {
/// El archivo que publica speakrs en GitHub y lleva el programa adentro.
struct Publicado {
    std::string nombre, sha256;
    std::uint64_t bytes;
};
}  // namespace

const std::vector<Paquete>& paquetes_de_taqui() {
    static const std::vector<Paquete> paquetes = [] {
        // Revisiones fijas: lo que se baja es siempre lo mismo.
        const std::string modelos = "https://huggingface.co/avencera/speakrs-models/resolve/67f963b6a1d94fcd4678948237b3cc8bd69bf1d8/";
        const std::string whisper = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/";
        const std::map<std::string, std::uint64_t> tamanos = {
            {"modelos/plda_lda.npy", 131200}, {"modelos/plda_mean1.npy", 2176}, {"modelos/plda_mean2.npy", 640},
            {"modelos/plda_mu.npy", 1152}, {"modelos/plda_phi.npy", 1152}, {"modelos/plda_psi.npy", 1152},
            {"modelos/plda_tr.npy", 131200}, {"modelos/segmentation-3.0.safetensors", 5897576},
            {"modelos/wespeaker-multimask-tail.safetensors", 26527656},
            {"modelos/wespeaker-voxceleb-resnet34.min_num_samples.txt", 4}, {"ggml-medium.bin", 1533763059}};
#ifdef _WIN32
        const Publicado publicado{std::string("speakrs-v") + version_speakrs + "-x86_64-pc-windows-msvc.zip",
                                     "abf662e35ca992dc21958b6999713a67ad7eae673e78150237a87fe728b03330", 19898488};
        constexpr std::uint64_t tamano_del_binario = 96882688;
#else
        const Publicado publicado{std::string("speakrs-v") + version_speakrs + "-x86_64-unknown-linux-gnu.tar.gz",
                                     "a886863ea86512bc4a33b90a02916d1ea7cedd732c3d02929d6d0f9957f10b06", 21371330};
        constexpr std::uint64_t tamano_del_binario = 96757000;
#endif
        Paquete speakrs{std::string("speakrs-") + version_speakrs, "speakrs", {}};
        for (const auto& fijado : fijados()) {
            Pieza pieza{fijado.ruta, fijado.sha256, tamano_del_binario, {}, {}, false};
            if (fijado.ruta.starts_with("modelos/")) {
                pieza.bytes = tamanos.at(fijado.ruta);
                pieza.descarga = {modelos + fijado.ruta.substr(8), fijado.sha256, pieza.bytes};
            } else {
                // El binario viene dentro del archivo de la publicación de GitHub, de donde se saca.
                pieza.ejecutable = true;
                pieza.miembro = fijado.ruta;
                pieza.descarga = {std::string("https://github.com/avencera/speakrs/releases/download/v") + version_speakrs + "/" +
                                      publicado.nombre, publicado.sha256, publicado.bytes};
            }
            speakrs.piezas.push_back(pieza);
        }
        Paquete texto{std::string("whisper-") + version_whisper, "whisper.cpp", {}};
        for (const auto& fijado : fijados_whisper()) {
            Pieza pieza{fijado.ruta, fijado.sha256, tamanos.at(fijado.ruta), {}, {}, false};
            pieza.descarga = {whisper + fijado.ruta, fijado.sha256, pieza.bytes};
            texto.piezas.push_back(pieza);
        }
        return std::vector<Paquete>{speakrs, texto};
    }();
    return paquetes;
}

}  // namespace taqui::motores
