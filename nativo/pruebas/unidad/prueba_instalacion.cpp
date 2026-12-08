// Instalar motores y modelos: bajar con SHA-256 verificado o traer de una carpeta. Los servidores son archivos locales
// (file://), así que no hace falta red; lo que se prueba es qué queda en disco.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "audio/huella.h"
#include "audio/rutas.h"
#include "flujo/etapas.h"
#include "motores/instalar.h"
#include "motores/speakrs.h"
#include "motores/whisper.h"

namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using namespace taqui::motores;

namespace {

void escribir(const fs::path& ruta, const std::string& contenido) {
    fs::create_directories(ruta.parent_path());
    std::ofstream(ruta, std::ios::binary) << contenido;
}

std::string leer(const fs::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
}

bool hay_curl() { return std::system("curl --version >/dev/null 2>&1") == 0; }

std::string sha(const std::string& bytes) { return taqui::audio::sha256_de_bytes(bytes); }

constexpr const char* pesos = "pesos de mentira, bastante más largos que cuatro bytes";
constexpr const char* programa = "#!/bin/sh\necho programa de mentira\n";

/// Un «servidor» con dos archivos y un motor que los necesita.
struct Banco {
    fs::path raiz, servidor, motores;
    std::vector<Paquete> paquetes;
    OpcionesInstalacion opciones;
    std::vector<std::string> dicho;

    explicit Banco(const char* nombre) : raiz(fs::temp_directory_path() / ("taqui-instalar-" + std::string(nombre))) {
        fs::remove_all(raiz);
        servidor = raiz / "servidor";
        motores = raiz / "motores";
        fs::create_directories(servidor);
        fs::create_directories(motores);
        escribir(servidor / "pesos.bin", pesos);
        escribir(servidor / "programa", programa);
        Pieza modelo;
        modelo.ruta = "modelos/pesos.bin";
        modelo.sha256 = sha(pesos);
        modelo.bytes = std::string(pesos).size();
        modelo.descarga = {url("pesos.bin"), modelo.sha256, modelo.bytes};
        Pieza ejecutable;
        ejecutable.ruta = "programa";
        ejecutable.sha256 = sha(programa);
        ejecutable.bytes = std::string(programa).size();
        ejecutable.ejecutable = true;
        ejecutable.descarga = {url("programa"), ejecutable.sha256, ejecutable.bytes};
        paquetes = {{"motor-1.0", "el motor de mentira", {modelo, ejecutable}}};
        opciones.motores = motores;
        opciones.protocolos = "=file";
        opciones.decir = [this](const std::string& linea) { dicho.push_back(linea); };
    }
    ~Banco() { fs::remove_all(raiz); }

    std::string url(const std::string& archivo) const { return "file://" + (servidor / archivo).string(); }
    fs::path puesto(const std::string& ruta) const { return motores / "motor-1.0" / ruta; }
    bool quedo_a_medias() const {
        for (const auto& e : fs::recursive_directory_iterator(motores))
            if (e.path().extension() == ".parte") return true;
        return false;
    }
};

}  // namespace

TEST_CASE("Con los archivos bien, se bajan, se verifican y quedan con su nombre", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("bien");
    const auto hecho = instalar(b.paquetes, b.opciones);
    CHECK(hecho.puestos == 2);
    CHECK(hecho.ya_estaban == 0);
    CHECK(leer(b.puesto("modelos/pesos.bin")) == pesos);
    CHECK(leer(b.puesto("programa")) == programa);
    CHECK_FALSE(b.quedo_a_medias());
    // Un programa tiene que poder ejecutarse.
    CHECK((fs::status(b.puesto("programa")).permissions() & fs::perms::owner_exec) != fs::perms::none);
    // Y con eso instalado, no falta nada.
    CHECK(faltantes(b.paquetes, b.motores).empty());
}

TEST_CASE("Una descarga cortada no se usa", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("cortada");
    escribir(b.servidor / "pesos.bin", std::string(pesos).substr(0, 10));
    CHECK_THROWS_WITH(instalar(b.paquetes, b.opciones), ContainsSubstring("pesos.bin") && ContainsSubstring("no es el esperado"));
    CHECK_FALSE(fs::exists(b.puesto("modelos/pesos.bin")));
    CHECK_FALSE(b.quedo_a_medias());
    CHECK(faltantes(b.paquetes, b.motores).size() >= 1);
}

TEST_CASE("Un archivo alterado en el servidor tampoco se usa", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("alterada");
    std::string alterado = pesos;
    alterado[3] = 'X';  // el mismo largo, otro contenido
    escribir(b.servidor / "pesos.bin", alterado);
    CHECK_THROWS_WITH(instalar(b.paquetes, b.opciones), ContainsSubstring("no es el esperado"));
    CHECK_FALSE(fs::exists(b.puesto("modelos/pesos.bin")));
}

TEST_CASE("Un archivo ya puesto pero alterado se reemplaza; uno bueno no se vuelve a bajar", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("existente");
    escribir(b.puesto("modelos/pesos.bin"), "alterado a mano");
    escribir(b.puesto("programa"), programa);
    // El servidor ya no tiene el programa: si intentara bajarlo, fallaría.
    fs::remove(b.servidor / "programa");
    const auto hecho = instalar(b.paquetes, b.opciones);
    CHECK(hecho.puestos == 1);
    CHECK(hecho.ya_estaban == 1);
    CHECK(leer(b.puesto("modelos/pesos.bin")) == pesos);
}

TEST_CASE("Una descarga a medias se retoma", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("retomar");
    escribir(b.puesto("modelos/pesos.bin.parte"), std::string(pesos).substr(0, 20));
    const auto hecho = instalar(b.paquetes, b.opciones);
    CHECK(hecho.puestos == 2);
    CHECK(leer(b.puesto("modelos/pesos.bin")) == pesos);
    CHECK_FALSE(b.quedo_a_medias());
}

TEST_CASE("Un resto viejo que no sirve no impide instalar", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("resto");
    escribir(b.puesto("modelos/pesos.bin.parte"), std::string(5000, 'z'));  // más largo que el archivo
    instalar(b.paquetes, b.opciones);
    CHECK(leer(b.puesto("modelos/pesos.bin")) == pesos);
}

TEST_CASE("Si lo pedido no existe, no queda nada con el nombre final", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("inexistente");
    fs::remove(b.servidor / "pesos.bin");
    CHECK_THROWS_AS(instalar(b.paquetes, b.opciones), ErrorMotor);
    CHECK_FALSE(fs::exists(b.puesto("modelos/pesos.bin")));
}

TEST_CASE("Solo se baja por https, salvo que se permita otra cosa", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("protocolo");
    b.opciones.protocolos = "=https";
    CHECK_THROWS_AS(instalar(b.paquetes, b.opciones), ErrorMotor);
    CHECK_FALSE(fs::exists(b.puesto("modelos/pesos.bin")));
}

TEST_CASE("Un .tar.gz entrega solo el archivo que se espera", "[instalar]") {
    if (!hay_curl() || std::system("tar --version >/dev/null 2>&1") != 0) SKIP("sin curl o tar");
    Banco b("tar");
    const fs::path carpeta = b.raiz / "armado";
    escribir(carpeta / "speakrs", programa);
    REQUIRE(std::system(("tar -czf '" + (b.servidor / "paquete.tar.gz").string() + "' -C '" + carpeta.string() + "' speakrs").c_str()) == 0);
    auto& pieza = b.paquetes[0].piezas[1];
    pieza.miembro = "speakrs";
    pieza.descarga = {b.url("paquete.tar.gz"), taqui::audio::sha256_de(b.servidor / "paquete.tar.gz"),
                      fs::file_size(b.servidor / "paquete.tar.gz")};
    instalar(b.paquetes, b.opciones);
    CHECK(leer(b.puesto("programa")) == programa);
    CHECK_FALSE(b.quedo_a_medias());
    // Si el paquete está alterado, no se extrae nada.
    fs::remove(b.puesto("programa"));
    escribir(b.servidor / "paquete.tar.gz", "no es un tar");
    CHECK_THROWS_WITH(instalar(b.paquetes, b.opciones), ContainsSubstring("no es el esperado"));
    CHECK_FALSE(fs::exists(b.puesto("programa")));
}

TEST_CASE("Un .zip entrega solo el archivo que se espera", "[instalar]") {
    // El .zip de speakrs para Windows se abre con el `tar` de Windows (bsdtar); el GNU tar de Linux no abre .zip.
    if (!hay_curl()) SKIP("sin curl");
    Banco b("zip");
    const fs::path carpeta = b.raiz / "armado";
    escribir(carpeta / "speakrs", programa);
    const fs::path zip = b.servidor / "paquete.zip";
    if (std::system(("tar -a -cf '" + zip.string() + "' -C '" + carpeta.string() + "' speakrs >/dev/null 2>&1").c_str()) != 0 || !fs::exists(zip))
        SKIP("este tar no arma .zip");
    auto& pieza = b.paquetes[0].piezas[1];
    pieza.miembro = "speakrs";
    pieza.descarga = {b.url("paquete.zip"), taqui::audio::sha256_de(zip), fs::file_size(zip)};
    instalar(b.paquetes, b.opciones);
    CHECK(leer(b.puesto("programa")) == programa);
    CHECK_FALSE(b.quedo_a_medias());
}

TEST_CASE("Desde una carpeta, sin bajar nada", "[instalar]") {
    Banco b("carpeta");
    b.opciones.protocolos = "=https";  // por si intentara la red: con https las URLs de mentira no andan
    b.opciones.desde = b.servidor;     // los archivos sueltos
    const auto hecho = instalar(b.paquetes, b.opciones);
    CHECK(hecho.puestos == 2);
    CHECK(leer(b.puesto("modelos/pesos.bin")) == pesos);
    CHECK(leer(b.puesto("programa")) == programa);
    CHECK_FALSE(b.quedo_a_medias());
}

TEST_CASE("Desde una carpeta con la misma disposición que la de motores", "[instalar]") {
    Banco b("disposicion");
    b.opciones.desde = b.raiz / "copia";
    escribir(b.opciones.desde / "motor-1.0" / "modelos" / "pesos.bin", pesos);
    escribir(b.opciones.desde / "motor-1.0" / "programa", programa);
    CHECK(instalar(b.paquetes, b.opciones).puestos == 2);
}

TEST_CASE("Desde una carpeta, un archivo alterado o que falta no se instala", "[instalar]") {
    Banco b("carpeta-mal");
    b.opciones.desde = b.servidor;
    escribir(b.servidor / "pesos.bin", "cualquier otra cosa");
    CHECK_THROWS_WITH(instalar(b.paquetes, b.opciones), ContainsSubstring("no es el esperado"));
    CHECK_FALSE(fs::exists(b.puesto("modelos/pesos.bin")));
    CHECK_FALSE(b.quedo_a_medias());

    fs::remove(b.servidor / "pesos.bin");
    CHECK_THROWS_WITH(instalar(b.paquetes, b.opciones), ContainsSubstring("pesos.bin") && ContainsSubstring("No está"));
}

TEST_CASE("Desde una carpeta con el .tar.gz tal como se publica", "[instalar]") {
    if (std::system("tar --version >/dev/null 2>&1") != 0) SKIP("sin tar");
    Banco b("carpeta-tar");
    const fs::path carpeta = b.raiz / "armado";
    escribir(carpeta / "speakrs", programa);
    REQUIRE(std::system(("tar -czf '" + (b.raiz / "paquete.tar.gz").string() + "' -C '" + carpeta.string() + "' speakrs").c_str()) == 0);
    auto& pieza = b.paquetes[0].piezas[1];
    pieza.miembro = "speakrs";
    pieza.descarga = {"https://ejemplo.invalid/paquete.tar.gz", taqui::audio::sha256_de(b.raiz / "paquete.tar.gz"), 0};
    b.opciones.desde = b.raiz;
    escribir(b.raiz / "pesos.bin", pesos);
    CHECK(instalar(b.paquetes, b.opciones).puestos == 2);
    CHECK(leer(b.puesto("programa")) == programa);
}

TEST_CASE("Cancelar corta sin dejar nada con el nombre final", "[instalar]") {
    if (!hay_curl()) SKIP("sin curl");
    Banco b("cancelar");
    b.opciones.cancelar = [] { return true; };
    CHECK_THROWS_AS(instalar(b.paquetes, b.opciones), Cancelado);
    CHECK_FALSE(fs::exists(b.puesto("modelos/pesos.bin")));
}

TEST_CASE("Faltantes: lo que no está o tiene otro tamaño", "[instalar]") {
    Banco b("faltantes");
    CHECK(faltantes(b.paquetes, b.motores).size() == 2);
    escribir(b.puesto("modelos/pesos.bin"), pesos);
    escribir(b.puesto("programa"), "otro largo");
    const auto faltan = faltantes(b.paquetes, b.motores);
    REQUIRE(faltan.size() == 1);
    CHECK_THAT(faltan[0], ContainsSubstring("programa"));
}

TEST_CASE("Los paquetes de taqui son los mismos archivos que verifica cada motor", "[instalar]") {
    const auto& paquetes = paquetes_de_taqui();
    REQUIRE(paquetes.size() == 2);
    std::size_t piezas = 0;
    for (const auto& paquete : paquetes)
        for (const auto& pieza : paquete.piezas) {
            ++piezas;
            CHECK_THAT(pieza.descarga.url, ContainsSubstring("https://"));
            CHECK(pieza.descarga.sha256.size() == 64);
            CHECK(pieza.sha256.size() == 64);
            CHECK(pieza.bytes > 0);
        }
    CHECK(piezas == fijados().size() + fijados_whisper().size());
    for (const auto& fijado : fijados()) {
        bool esta = false;
        for (const auto& pieza : paquetes[0].piezas) esta = esta || (pieza.ruta == fijado.ruta && pieza.sha256 == fijado.sha256);
        CHECK(esta);
    }
    for (const auto& fijado : fijados_whisper()) {
        bool esta = false;
        for (const auto& pieza : paquetes[1].piezas) esta = esta || (pieza.ruta == fijado.ruta && pieza.sha256 == fijado.sha256);
        CHECK(esta);
    }
}

TEST_CASE("La etapa instalar: argumentos y una carpeta que no tiene lo que hace falta", "[instalar]") {
    const fs::path raiz = fs::temp_directory_path() / "taqui-instalar-etapa";
    fs::remove_all(raiz);
    fs::create_directories(raiz / "vacia");
    std::ostringstream salida, errores;
    // Sin --desde ni red alguna: una carpeta vacía de la que traer.
    CHECK(taqui::flujo::correr_etapa({"instalar", "--desde", (raiz / "vacia").string(), "--motores", (raiz / "m").string()},
                                     salida, errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("No está"));
    CHECK_FALSE(fs::exists(raiz / "m" / "speakrs-0.8.1" / "speakrs"));
    // Argumentos que no son de esta etapa.
    CHECK(taqui::flujo::correr_etapa({"instalar", "--reunion", (raiz / "r").string()}, salida, errores) == 2);
    CHECK(taqui::flujo::correr_etapa({"instalar", "algo"}, salida, errores) == 2);
    CHECK(taqui::flujo::correr_etapa({"voces", "--reunion", (raiz / "r").string(), "--desde", (raiz / "vacia").string()}, salida,
                                     errores) == 2);
    fs::remove_all(raiz);
}

TEST_CASE("Procesar sin motores falla antes de tocar nada y dice cómo instalarlos", "[instalar]") {
    const fs::path raiz = fs::temp_directory_path() / "taqui-instalar-previa";
    fs::remove_all(raiz);
    fs::create_directories(raiz / "motores");
    escribir(raiz / "audio.wav", "no importa");
    std::ostringstream salida, errores;
    CHECK(taqui::flujo::correr_etapa({"procesar", "--reunion", (raiz / "reunion").string(), (raiz / "audio.wav").string(),
                                      "--motores", (raiz / "motores").string()},
                                     salida, errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("--etapa instalar"));
    CHECK_THAT(errores.str(), ContainsSubstring("speakrs-0.8.1/speakrs"));
    CHECK_FALSE(fs::exists(raiz / "reunion"));  // ni siquiera se creó la reunión
    fs::remove_all(raiz);
}
