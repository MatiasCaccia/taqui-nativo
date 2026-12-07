// De los audios a la transcripción: qué etapas corren, qué se reutiliza y qué queda anotado. Las dos etapas pesadas son
// de mentira.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/ingesta.h"
#include "banco.h"
#include "flujo/bloqueo.h"
#include "flujo/etapas.h"
#include "flujo/identificacion.h"
#include "flujo/procesamiento.h"
#include "flujo/reuniones.h"

using namespace banco;
using Catch::Matchers::ContainsSubstring;
using taqui::flujo::anotar_asociacion;

TEST_CASE("Procesar corre las etapas, junta texto y voces y lo anota", "[procesamiento]") {
    Banco b("entero");
    b.opciones.dispositivo = "gpu";
    const auto p = correr(b);
    CHECK(p.ejecutadas == Etapas{"preparar", "voces", "transcribir", "asociar"});
    CHECK(p.reutilizadas.empty());
    REQUIRE(b.pedidas() == Etapas{"voces", "transcribir"});
    const std::string motores = b.opciones.motores.string(), reunion = b.reunion.string();
    CHECK(b.pedidos[0] == Etapas{"voces", "--reunion", reunion, "--dispositivo", "cuda", "--motores", motores});
    CHECK(b.pedidos[1] == Etapas{"transcribir", "--reunion", reunion, "--dispositivo", "gpu", "--motores", motores});
    CHECK(std::find(b.dicho.begin(), b.dicho.end(), "trabajando en voces") != b.dicho.end());
    CHECK_THAT(leer(b.reunion / "transcription.json"), ContainsSubstring("Arrancamos ya."));

    const json estado = b.estado();
    CHECK(estado.at("version") == 2);
    CHECK(estado.at("estado") == "completado");
    CHECK(estado.at("error").is_null());
    for (const char* etapa : {"preparar", "voces", "transcribir", "asociar"})
        CHECK(estado.at("etapas").contains(etapa));
    const auto reuniones = taqui::flujo::listar_reuniones(b.raiz);
    REQUIRE(reuniones.size() == 1);
    CHECK(reuniones[0].estado == taqui::flujo::Estado::completada);
}

TEST_CASE("Volver a procesar no repite nada ni borra los nombres", "[procesamiento]") {
    Banco b("repetir");
    correr(b);
    taqui::flujo::guardar_nombres(b.reunion, std::map<std::string, std::string>{{"SPEAKER_00", "Ana"}});
    anotar_asociacion(b.reunion);
    const std::string con_nombres = leer(b.reunion / "transcription.json");
    b.pedidos.clear();
    for (const bool con_fuentes : {true, false}) {
        if (!con_fuentes) b.opciones.fuentes.clear();
        const auto p = correr(b);
        CHECK(p.ejecutadas.empty());
        CHECK(p.reutilizadas == Etapas{"preparar", "voces", "transcribir", "asociar"});
    }
    CHECK(b.pedidos.empty());
    CHECK(leer(b.reunion / "transcription.json") == con_nombres);
}

TEST_CASE("Después de un fallo se retoma sin repetir lo terminado", "[procesamiento]") {
    Banco b("retomar");
    exigir_ffmpeg(b);
    b.falla_en = "transcribir";
    CHECK_THROWS_WITH(correr(b), ContainsSubstring("se rompió transcribir"));
    CHECK(b.estado().at("estado") == "fallido");
    CHECK(b.estado().at("etapa") == "transcribir");
    CHECK_THAT(b.estado().at("error").get<std::string>(), ContainsSubstring("se rompió"));

    b.falla_en.clear();
    b.pedidos.clear();
    b.opciones.fuentes.clear();
    fs::remove(b.fuente);  // la copia que quedó en la reunión alcanza
    const auto p = correr(b);
    CHECK(p.reutilizadas == Etapas{"preparar", "voces"});
    CHECK(b.pedidas() == Etapas{"transcribir"});
    CHECK(b.estado().at("estado") == "completado");
}

TEST_CASE("Lo que cambió se rehace, junto con lo que sale de eso", "[procesamiento]") {
    Banco b("cambios");
    correr(b);
    escribir(b.reunion / "asr.json", "{}");
    b.pedidos.clear();
    auto p = correr(b);
    CHECK(b.pedidas() == Etapas{"transcribir"});
    CHECK(p.reutilizadas == Etapas{"preparar", "voces", "asociar"});  // salió igual: la asociación sigue valiendo

    escribir(b.fuente, wav(2));
    b.pedidos.clear();
    p = correr(b);
    CHECK(p.ejecutadas == Etapas{"preparar", "voces", "transcribir", "asociar"});
}

TEST_CASE("Con la reunión ocupada no se procesa", "[procesamiento]") {
    Banco b("ocupada");
    fs::create_directories(b.reunion);
    {
        const taqui::flujo::Bloqueo ocupada(b.reunion);
        CHECK_THROWS_WITH(procesar(b.reunion, b.opciones), ContainsSubstring("Otra ejecución"));
        CHECK_FALSE(fs::exists(b.reunion / "workflow.json"));
    }
    const auto p = correr(b);
    CHECK(p.ejecutadas.size() == 4);
}

TEST_CASE("Al cortar queda anotado como cancelado", "[procesamiento]") {
    Banco b("cortar");
    exigir_ffmpeg(b);
    bool cortar = false;
    b.opciones.cancelar = [&] { return cortar; };
    const auto falso = b.opciones.correr;
    b.opciones.correr = [&](const auto& argumentos, const auto& linea, const auto& cancelar) {
        if (argumentos.at(0) == "transcribir") {
            cortar = true;
            throw taqui::flujo::CorteDeProceso();
        }
        falso(argumentos, linea, cancelar);
    };
    CHECK_THROWS_AS(correr(b), taqui::flujo::CorteDeProceso);
    CHECK(b.estado().at("estado") == "cancelado");
    CHECK(b.estado().at("etapas").contains("voces"));
}

TEST_CASE("Cortar mientras importa queda como cancelado, no como falla", "[procesamiento]") {
    Banco b("cortar-al-importar");
    exigir_ffmpeg(b);
    escribir(b.fuente, "esto no es audio");  // la importación falla, como cuando el corte alcanza a FFmpeg
    int preguntas = 0;
    b.opciones.cancelar = [&] { return ++preguntas > 1; };  // el pedido llega con la etapa ya empezada
    CHECK_THROWS_AS(correr(b), taqui::flujo::CorteDeProceso);
    CHECK(b.estado().at("estado") == "cancelado");
    CHECK(b.estado().at("error").is_null());
}

TEST_CASE("Rehacer la asociación conserva los nombres mientras las voces sean las mismas", "[procesamiento]") {
    Banco b("nombres");
    correr(b);
    taqui::flujo::guardar_nombres(b.reunion, std::map<std::string, std::string>{{"SPEAKER_00", "Ana"}});
    // sin anotar_asociacion: como si hubieran matado a `nombres` justo antes
    auto p = correr(b);
    CHECK(p.ejecutadas == Etapas{"asociar"});
    CHECK_THAT(leer(b.reunion / "transcription.json"), ContainsSubstring("Ana"));
    CHECK_THAT(leer(b.reunion / "speakers.json"), ContainsSubstring("Ana"));

    fs::remove(b.reunion / "transcription.json");
    correr(b);
    CHECK_THAT(leer(b.reunion / "transcription.json"), ContainsSubstring("Ana"));

    escribir(b.reunion / "diarization.json", "{}");  // se separan las voces de nuevo y salen distintas
    const auto falso = b.opciones.correr;
    b.opciones.correr = [&](const auto& argumentos, const auto& linea, const auto& cancelar) {
        falso(argumentos, linea, cancelar);
        if (argumentos.at(0) == "voces")
            escribir(b.reunion / "diarization.json", R"({"segments":[{"start":0.5,"end":6.0,"speaker":"SPEAKER_00"}]})");
    };
    correr(b);
    CHECK_THAT(leer(b.reunion / "transcription.json"), !ContainsSubstring("Ana"));
    CHECK_FALSE(fs::exists(b.reunion / "speakers.json"));
}

#ifdef __linux__
TEST_CASE("Si no hay lugar al publicar, el mensaje lo dice y queda lo anterior", "[procesamiento]") {
    Banco b("sin-lugar");
    correr(b);
    const std::string antes = leer(b.reunion / "transcription.json");
    fs::create_symlink("/dev/full", b.reunion / "transcription.json.tmp");  // escribir ahí da «disco lleno»
    CHECK_THROWS_WITH(taqui::flujo::guardar_nombres(b.reunion, std::nullopt), ContainsSubstring("No queda espacio"));
    CHECK(leer(b.reunion / "transcription.json") == antes);
}
#endif

TEST_CASE("Las líneas de avance se escriben y se entienden igual", "[procesamiento]") {
    using taqui::flujo::entender_linea;
    using Tipo = taqui::flujo::Novedad::Tipo;
    const auto empieza = entender_linea(taqui::flujo::linea_de_inicio("voces"));
    CHECK(empieza.tipo == Tipo::empieza);
    CHECK(empieza.etapa == "voces");
    const auto reuso = entender_linea(taqui::flujo::linea_de_reuso("transcribir"));
    CHECK(reuso.tipo == Tipo::ya_estaba);
    CHECK(reuso.etapa == "transcribir");
    const auto avance = entender_linea(taqui::flujo::linea_de_avance(48));
    CHECK(avance.tipo == Tipo::avance);
    CHECK(avance.porcentaje == 48);
    for (const char* otra : {"", "Listo: la transcripción está en /x.", "Avance: mucho", "Etapa", "2 voces en 29 intervenciones"})
        CHECK(entender_linea(otra).tipo == Tipo::otra);
}

TEST_CASE("Sin volver a elegir los audios se retoma una importación que no terminó", "[procesamiento]") {
    Banco b("sin-importar");
    exigir_ffmpeg(b);
    escribir(b.fuente, "todavía no es audio");
    CHECK_THROWS(correr(b));
    escribir(b.fuente, wav(1));
    b.opciones.fuentes.clear();
    const auto p = correr(b);
    CHECK(p.ejecutadas == Etapas{"preparar", "voces", "transcribir", "asociar"});
}

TEST_CASE("La lista dice qué se puede reanudar y por qué quedó así", "[procesamiento]") {
    Banco b("lista");
    exigir_ffmpeg(b);
    b.falla_en = "transcribir";
    CHECK_THROWS(correr(b));
    auto reunion = taqui::flujo::listar_reuniones(b.raiz).at(0);
    CHECK(reunion.estado == taqui::flujo::Estado::fallida);
    CHECK(reunion.reanudable);
    CHECK(reunion.etapa == "transcribir");
    CHECK_THAT(reunion.error, ContainsSubstring("se rompió"));
    b.falla_en.clear();
    correr(b);
    CHECK_FALSE(taqui::flujo::listar_reuniones(b.raiz).at(0).reanudable);

    escribir(b.reunion / "workflow.json", R"({"version":1,"estado":"fallido","etapa":"diarizar","error":"x"})");
    fs::remove(b.reunion / "transcription.json");
    CHECK_FALSE(taqui::flujo::listar_reuniones(b.raiz).at(0).reanudable);  // es de la app en Python
}

TEST_CASE("Una reunión de la app en Python no se modifica", "[procesamiento]") {
    Banco b("python");
    fs::create_directories(b.reunion);
    const std::string anterior = R"({"version":1,"estado":"completado","etapas":{}})";
    escribir(b.reunion / "workflow.json", anterior);
    CHECK_THROWS_WITH(procesar(b.reunion, b.opciones), ContainsSubstring("app en Python"));
    std::ostringstream salida, errores;
    for (const char* etapa : {"voces", "transcribir"}) {
        errores.str("");
        CHECK(taqui::flujo::correr_etapa({etapa, "--reunion", b.reunion.string()}, salida, errores) == 1);
        CHECK_THAT(errores.str(), ContainsSubstring("app en Python"));
    }
    CHECK(leer(b.reunion / "workflow.json") == anterior);
    CHECK(std::distance(fs::directory_iterator(b.reunion), fs::directory_iterator()) <= 2);  // a lo sumo, el candado
}

TEST_CASE("La etapa procesar por terminal: argumentos", "[procesamiento]") {
    std::ostringstream salida, errores;
    CHECK(taqui::flujo::correr_etapa({"procesar"}, salida, errores) == 2);
    CHECK(taqui::flujo::correr_etapa({"procesar", "--reunion", "r", "--dispositivo", "cuda"}, salida, errores) == 2);
}
