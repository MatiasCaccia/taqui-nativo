// Exportar la transcripción y borrar el audio, con las reglas de src/pipeline/borrado.py. Los casos salen de
// tests/integracion/test_exportar_y_borrar.py; sin minuta, porque acá no la hay.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>

#include "audio/huella.h"
#include "banco.h"
#include "flujo/borrado.h"
#include "flujo/etapas.h"
#include "flujo/identificacion.h"
#include "flujo/lectura.h"
#include "flujo/reuniones.h"

using namespace banco;
using Catch::Matchers::ContainsSubstring;
using taqui::flujo::exportar_y_borrar_audio;
using taqui::flujo::OpcionesBorrado;
using taqui::flujo::vista_previa_borrado;

namespace {

/// Una reunión completada de dos audios: `grabada` figura como hecha por la app en Python; `cargado`, no.
struct Terminada {
    Banco b;
    fs::path grabada, cargado, destino;
    OpcionesBorrado opciones;

    explicit Terminada(const char* nombre) : b(nombre) {
        exigir_ffmpeg(b);
        grabada = fs::weakly_canonical(b.fuente);
        cargado = fs::weakly_canonical(b.raiz) / "subido.wav";
        escribir(cargado, wav(7));
        destino = b.raiz / "exportado";
        opciones.registro = b.raiz / "estado" / "grabaciones.jsonl";
        reportar(grabada);
        registrar(grabada);
        b.opciones.fuentes = {grabada, cargado};
        correr(b);
    }
    /// El reporte que src.captura deja al lado de la grabación.
    void reportar(const fs::path& audio, json cambios = json::object()) {
        json reporte = {{"archivo", audio.filename().string()}, {"estado", "completa"},
                        {"sha256_wav", taqui::audio::sha256_de(audio)}};
        reporte.update(cambios);
        escribir(fs::path(audio).replace_extension(".json"), reporte.dump());
    }
    /// La línea del registro privado de la app en Python.
    void registrar(const fs::path& audio) {
        fs::create_directories(opciones.registro.parent_path());
        std::ofstream(opciones.registro, std::ios::binary | std::ios::app)
            << json{{"archivo", audio.string()}, {"sha256", taqui::audio::sha256_de(audio)}}.dump() << "\n";
    }
    taqui::flujo::Borrado borrar() { return exportar_y_borrar_audio(b.reunion, destino, opciones); }
    std::map<std::string, std::string> todo() const {
        std::map<std::string, std::string> archivos;
        for (const auto& e : fs::recursive_directory_iterator(b.raiz))
            if (e.is_regular_file()) archivos[e.path().string()] = leer(e.path());
        return archivos;
    }
};

std::string motivo(const taqui::flujo::Borrado& r, const fs::path& archivo) {
    for (const auto& c : r.conservados)
        if (c.archivo == archivo.string()) return c.motivo;
    return {};
}

}  // namespace

TEST_CASE("La vista previa dice qué se borra y qué queda, sin tocar nada", "[borrado]") {
    Terminada t("vista");
    const auto antes = t.todo();
    const auto plan = vista_previa_borrado(t.b.reunion, t.opciones);
    std::vector<std::string> a_borrar;
    for (const auto& a : plan.a_borrar) a_borrar.push_back(a.archivo);
    CHECK(a_borrar == Etapas{"audio.wav", "fuentes/001-charla.wav", "fuentes/002-subido.wav", t.grabada.string()});
    REQUIRE(plan.conservados.size() == 1);
    CHECK(plan.conservados[0].archivo == t.cargado.string());
    auto despues = t.todo();
    despues.erase((t.b.reunion / ".workflow.lock").string());
    auto sin_candado = antes;
    sin_candado.erase((t.b.reunion / ".workflow.lock").string());
    CHECK(despues == sin_candado);
}

TEST_CASE("Exporta la transcripción y borra solo el audio que corresponde", "[borrado]") {
    Terminada t("exportar");
    const auto r = t.borrar();
    CHECK(leer(t.destino / "reunion-transcripcion.txt") ==
          "[00:01–00:01] SPEAKER_00: Arrancamos ya.\n[00:04–00:04] SPEAKER_01: De acuerdo.\n");
    CHECK(r.completo);
    CHECK_FALSE(fs::exists(t.b.reunion / "audio.wav"));
    CHECK_FALSE(fs::exists(t.b.reunion / "fuentes"));
    CHECK_FALSE(fs::exists(t.grabada));  // la hizo la app
    CHECK(fs::exists(fs::path(t.grabada).replace_extension(".json")));
    CHECK(fs::exists(t.cargado));  // cargado a mano: nunca se borra
    CHECK_THAT(motivo(r, t.cargado), ContainsSubstring("procedencia"));
    CHECK(fs::exists(t.b.reunion / "transcription.json"));
}

TEST_CASE("Sin audio la reunión se sigue leyendo, pero no se modifica", "[borrado]") {
    Terminada t("despues");
    t.borrar();
    const auto reuniones = taqui::flujo::listar_reuniones(t.b.raiz);
    REQUIRE(reuniones.size() == 1);
    CHECK(reuniones[0].estado == taqui::flujo::Estado::sin_audio);
    CHECK_FALSE(taqui::flujo::leer_reunion(t.b.reunion).filas.empty());

    t.b.opciones.fuentes = {t.cargado};
    CHECK_THROWS_WITH(correr(t.b), ContainsSubstring("audio de esta reunión se borró"));
    CHECK_THROWS_WITH(exportar_y_borrar_audio(t.b.reunion, t.b.raiz / "otra", t.opciones), ContainsSubstring("ya se borró"));
    for (const char* etapa : {"voces", "transcribir"}) {
        std::ostringstream salida, errores;
        CHECK(taqui::flujo::correr_etapa({etapa, "--reunion", t.b.reunion.string()}, salida, errores) == 1);
        CHECK_THAT(errores.str(), ContainsSubstring("audio de esta reunión se borró"));
    }
    std::ostringstream salida, errores;
    CHECK(taqui::flujo::correr_etapa({"nombres", "--reunion", t.b.reunion.string(), "--sin-nombres"}, salida, errores) == 1);

    escribir(t.b.reunion / "transcription.json", leer(t.b.reunion / "transcription.json") + " ");
    CHECK(taqui::flujo::listar_reuniones(t.b.raiz)[0].estado == taqui::flujo::Estado::ilegible);
    CHECK_THROWS_WITH(taqui::flujo::leer_reunion(t.b.reunion), ContainsSubstring("cambió después de borrar"));
}

TEST_CASE("Solo con una transcripción vigente y validada", "[borrado]") {
    SECTION("falta una etapa") {
        Banco b("incompleta");
        exigir_ffmpeg(b);
        b.falla_en = "transcribir";
        CHECK_THROWS(correr(b));
        CHECK_THROWS_WITH(exportar_y_borrar_audio(b.reunion, b.raiz / "exportado"), ContainsSubstring("completada"));
        CHECK(fs::exists(b.reunion / "audio.wav"));
        CHECK_FALSE(fs::exists(b.raiz / "exportado"));
    }
    SECTION("cambió algo después") {
        Terminada t("vencida");
        const std::string cual = GENERATE("audio.wav", "asr.json", "diarization.json", "transcription.json");
        escribir(t.b.reunion / cual, leer(t.b.reunion / cual) + " ");
        CHECK_THROWS_WITH(t.borrar(), ContainsSubstring("completada"));
        CHECK_THROWS_WITH(vista_previa_borrado(t.b.reunion, t.opciones), ContainsSubstring("completada"));
        CHECK(fs::exists(t.grabada));
        CHECK_FALSE(fs::exists(t.destino));
    }
}

TEST_CASE("No pisa una exportación ni exporta dentro de la reunión", "[borrado]") {
    Terminada t("destino");
    fs::create_directories(t.destino);
    escribir(t.destino / "reunion-transcripcion.txt", "otra cosa");
    CHECK_THROWS_WITH(t.borrar(), ContainsSubstring("no se sobrescrib"));
    CHECK(leer(t.destino / "reunion-transcripcion.txt") == "otra cosa");
    for (const char* dentro : {".", "fuentes", "fuentes/sub", "exportado"})
        CHECK_THROWS_WITH(exportar_y_borrar_audio(t.b.reunion, t.b.reunion / dentro, t.opciones),
                          ContainsSubstring("dentro de la reunión"));
    CHECK(fs::exists(t.b.reunion / "audio.wav"));
    CHECK(fs::exists(t.grabada));
    CHECK_FALSE(fs::exists(t.b.reunion / "exportado"));
}

TEST_CASE("Un corte durante el borrado se completa al reintentar", "[borrado]") {
    Terminada t("corte");
    const bool cambia_en_el_medio = GENERATE(false, true);
    int llamadas = 0;
    const auto de_verdad = t.opciones.borrar;
    t.opciones.borrar = [&](const fs::path& ruta) {
        if (++llamadas == 2) throw std::runtime_error("corte simulado");
        de_verdad(ruta);
    };
    CHECK_THROWS_WITH(t.borrar(), ContainsSubstring("corte simulado"));
    CHECK(t.b.estado().at("audio_borrado").at("completo") == false);
    CHECK(fs::exists(t.grabada));

    t.opciones.borrar = de_verdad;
    if (cambia_en_el_medio) escribir(t.grabada, leer(t.grabada) + "cambio");
    const auto r = t.borrar();
    CHECK(r.completo);
    CHECK_FALSE(fs::exists(t.b.reunion / "audio.wav"));
    CHECK(fs::exists(t.grabada) == cambia_en_el_medio);
    if (cambia_en_el_medio) CHECK_THAT(motivo(r, t.grabada), ContainsSubstring("cambió"));
}

TEST_CASE("Lo que Taquí anota como grabado se reconoce como propio", "[borrado]") {
    Terminada t("anotada");
    fs::remove(t.opciones.registro);
    taqui::flujo::registrar_grabacion(t.opciones.registro, t.grabada, taqui::audio::sha256_de(t.grabada));
    const json linea = json::parse(leer(t.opciones.registro));
    CHECK(linea.at("archivo") == t.grabada.string());
    CHECK(linea.at("fecha").get<std::string>().size() == 25);  // como la anota la app en Python
    t.borrar();
    CHECK_FALSE(fs::exists(t.grabada));
}

TEST_CASE("Sin procedencia comprobada el original queda", "[borrado]") {
    Terminada t("procedencia");
    SECTION("un reporte que no la respalda") {
        const json cambios = GENERATE(json{{"sha256_wav", nullptr}}, json{{"sha256_wav", std::string(64, '0')}},
                                      json{{"estado", "grabando"}}, json{{"archivo", "otro.wav"}});
        t.reportar(t.grabada, cambios);
    }
    SECTION("un reporte correcto, pero la app no lo registró") { fs::remove(t.opciones.registro); }
    SECTION("sin reporte") { fs::remove(fs::path(t.grabada).replace_extension(".json")); }
    const auto r = t.borrar();
    CHECK(fs::exists(t.grabada));
    CHECK_THAT(motivo(r, t.grabada), ContainsSubstring("procedencia"));
}

TEST_CASE("La etapa exportar muestra qué haría y solo lo hace si se confirma", "[borrado]") {
    Terminada t("terminal");
#ifdef _WIN32
    _putenv_s("MIA_REGISTRO_GRABACIONES", t.opciones.registro.string().c_str());
#else
    setenv("MIA_REGISTRO_GRABACIONES", t.opciones.registro.c_str(), 1);
#endif
    const std::vector<std::string> pedido{"exportar", "--reunion", t.b.reunion.string(), "--salida", t.destino.string()};
    std::ostringstream salida, errores;
    CHECK(taqui::flujo::correr_etapa(pedido, salida, errores) == 0);
    CHECK_THAT(salida.str(), ContainsSubstring("audio.wav") && ContainsSubstring("--confirmar"));
    CHECK(fs::exists(t.b.reunion / "audio.wav"));
    CHECK_FALSE(fs::exists(t.destino));

    auto confirmado = pedido;
    confirmado.emplace_back("--confirmar");
    CHECK(taqui::flujo::correr_etapa(confirmado, salida, errores) == 0);
    CHECK_FALSE(fs::exists(t.b.reunion / "audio.wav"));
    CHECK(fs::exists(t.destino / "reunion-transcripcion.txt"));
}

TEST_CASE("Se ofrece borrar el audio mientras quede algo por borrar") {
    Terminada t("ofrecer");
    const auto borrable = [&] { return taqui::flujo::listar_reuniones(t.b.raiz).at(0).borrable; };
    CHECK(borrable());
    CHECK_FALSE(vista_previa_borrado(t.b.reunion, t.opciones).ya_exportada);

    auto cortado = t.opciones;
    cortado.borrar = [](const fs::path&) { throw std::runtime_error("el disco no contesta"); };
    CHECK_THROWS(exportar_y_borrar_audio(t.b.reunion, t.destino, cortado));
    CHECK(borrable());
    CHECK(vista_previa_borrado(t.b.reunion, t.opciones).ya_exportada);

    t.borrar();
    CHECK_FALSE(borrable());
}
