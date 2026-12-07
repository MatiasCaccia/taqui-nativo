// Qué reuniones se ven y cómo se lee una transcripción. Las reglas salen de src/interfaz/presentacion.py.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "flujo/lectura.h"
#include "flujo/reuniones.h"

namespace fs = std::filesystem;
using nlohmann::json;
using taqui::flujo::Estado;

namespace {

/// Una carpeta temporal que se borra al terminar la prueba.
struct Temporal {
    fs::path ruta;
    explicit Temporal(const char* nombre) : ruta(fs::temp_directory_path() / ("taqui-" + std::string(nombre))) {
        fs::remove_all(ruta);
        fs::create_directories(ruta);
    }
    ~Temporal() { fs::remove_all(ruta); }
};

void escribir(const fs::path& ruta, const std::string& contenido) {
    fs::create_directories(ruta.parent_path());
    std::ofstream(ruta, std::ios::binary) << contenido;
}

json fila(double ini, double fin, const char* voz, const char* texto, bool ambigua = false) {
    return {{"start", ini}, {"end", fin}, {"speaker", voz}, {"name", nullptr}, {"text", texto},
            {"overlap", false}, {"ambiguous", ambigua}};
}

const std::string transcripta = json{{"segments", {fila(0.0, 1.0, "SPEAKER_00", "Hola.")}}}.dump();

std::string workflow(const char* estado) { return json{{"estado", estado}}.dump(); }

/// Todo lo que hay bajo una carpeta, con el contenido de cada archivo y cuándo se escribió. De las subcarpetas solo
/// se anota que están: Windows actualiza sus fechas con demora, aunque nadie escriba.
std::map<std::string, std::pair<std::string, fs::file_time_type>> foto(const fs::path& carpeta) {
    std::map<std::string, std::pair<std::string, fs::file_time_type>> salida;
    for (const auto& item : fs::recursive_directory_iterator(carpeta)) {
        auto& anotado = salida[item.path().generic_string()];
        if (!item.is_regular_file()) continue;
        std::ifstream archivo(item.path(), std::ios::binary);
        anotado.first.assign(std::istreambuf_iterator<char>(archivo), {});
        anotado.second = fs::last_write_time(item.path());  // la del archivo, no la copia que trae el listado
    }
    return salida;
}

}  // namespace

TEST_CASE("lista las reuniones de una carpeta con su estado, nombre, fecha y duración") {
    const Temporal t("lista");
    escribir(t.ruta / "a" / "transcription.json", transcripta);
    escribir(t.ruta / "a" / "transcription.meta.json",
             R"({"fecha":"2026-11-28T10:30:00-03:00","duracion_audio_s":2880.5})");
    escribir(t.ruta / "a" / "ingesta.json", R"({"duracion_s":2881,"fuentes":[{"nombre_original":"Plan anual.m4a"}]})");
    escribir(t.ruta / "b" / "workflow.json", workflow("esperando_identificacion"));
    escribir(t.ruta / "b" / "transcription.json", transcripta);
    escribir(t.ruta / "c" / "workflow.json", workflow("fallido"));
    escribir(t.ruta / "d" / "workflow.json", workflow("cancelado"));
    escribir(t.ruta / "e" / "workflow.json", workflow("procesando"));
    escribir(t.ruta / "f" / "workflow.json", workflow("pendiente"));
    escribir(t.ruta / "g" / "transcription.json", "{roto");
    escribir(t.ruta / "h" / "workflow.json", workflow("cancelado"));
    escribir(t.ruta / "h" / "transcription.json", transcripta);
    escribir(t.ruta / "notas" / "apuntes.txt", "no es una reunión");
    escribir(t.ruta / "suelto.json", "{}");

    const auto reuniones = taqui::flujo::listar_reuniones(t.ruta);

    std::string estados;
    for (const auto& r : reuniones) estados += r.carpeta.filename().string() + std::to_string(static_cast<int>(r.estado));
    const auto n = [](Estado e) { return std::to_string(static_cast<int>(e)); };
    CHECK(estados == "a" + n(Estado::completada) + "b" + n(Estado::faltan_nombres) + "c" + n(Estado::fallida) + "d" +
                         n(Estado::cancelada) + "e" + n(Estado::sin_terminar) + "f" + n(Estado::sin_transcripcion) +
                         "g" + n(Estado::ilegible) + "h" + n(Estado::completada));
    REQUIRE(reuniones.size() == 8);
    CHECK(reuniones[0].nombre == "Plan anual");
    CHECK(reuniones[0].fecha == "2026-11-28T10:30:00-03:00");
    CHECK(reuniones[0].duracion_s == 2880.5);
    CHECK(reuniones[1].nombre == "b");
    CHECK(reuniones[1].fecha == "");
    CHECK_FALSE(reuniones[1].duracion_s);
}

TEST_CASE("una carpeta que no existe no tiene reuniones") {
    CHECK(taqui::flujo::listar_reuniones(fs::temp_directory_path() / "taqui-no-existe").empty());
}

TEST_CASE("listar y leer no escriben nada en las reuniones") {
    const Temporal t("solo-lectura");
    escribir(t.ruta / "a" / "transcription.json", transcripta);
    escribir(t.ruta / "b" / "workflow.json", workflow("fallido"));
    const auto antes = foto(t.ruta);

    taqui::flujo::listar_reuniones(t.ruta);
    taqui::flujo::leer_reunion(t.ruta / "a");

    CHECK(foto(t.ruta) == antes);
}

TEST_CASE("junta los turnos seguidos del mismo hablante si no hay dudas ni pausas largas") {
    const json datos = {{"segments",
                         {fila(0.0, 1.0, "A", "Hola"), fila(2.0, 3.0, "A", ", che."), fila(4.001, 5.0, "A", "Pausa."),
                          fila(5.0, 6.0, "A", "Duda.", true), fila(6.0, 7.0, "B", "Otra.")}}};

    const auto lectura = taqui::flujo::leer(datos);

    REQUIRE(lectura.filas.size() == 4);
    CHECK(lectura.filas[0].texto == "Hola, che.");
    CHECK(lectura.filas[0].detalle == "00:00:00.000 – 00:00:03.000");
    CHECK(lectura.filas[1].texto == "Pausa.");
    CHECK(lectura.filas[2].detalle == "00:00:05.000 – 00:00:06.000 · atribución ambigua");
    CHECK(lectura.filas[3].hablante == "B");
}

TEST_CASE("muestra el nombre, lo que no tiene hablante ni tiempo, y quiénes se detectaron") {
    const json datos = json::parse(R"({"segments":[
        {"start":3661.5,"end":3662.0,"speaker":"SPEAKER_00","name":"Lucía","text":"Sí.","overlap":true,
         "ambiguous":false,"timing":"segment","speakers_detected":[{"speaker":"SPEAKER_00","name":"Lucía"}],
         "source":{"segment":0,"start":0,"end":3}},
        {"start":null,"end":null,"speaker":null,"name":null,"text":"No.","overlap":null,"ambiguous":true,
         "timing":"unknown","speakers_detected":null,"source":{"segment":1,"start":0,"end":3}}]})");

    const auto lectura = taqui::flujo::leer(datos);

    REQUIRE(lectura.filas.size() == 2);
    CHECK(lectura.filas[0].hablante == "Lucía (SPEAKER_00)");
    CHECK(lectura.filas[0].detalle ==
          "01:01:01.500 – 01:01:02.000 · solapamiento · resolución temporal por segmento · "
          "hablantes detectados: Lucía (SPEAKER_00)");
    CHECK(lectura.filas[1].hablante == "Hablante no identificado");
    CHECK(lectura.filas[1].detalle == "Sin ubicación temporal verificable · atribución ambigua");
}

TEST_CASE("copia en Markdown sin interpretar el texto transcripto") {
    const json datos = {{"segments", {fila(0.0, 1.0, "SPEAKER_00", "_ojo_ con *esto* [1] a_b")}}};

    CHECK(taqui::flujo::a_markdown(taqui::flujo::leer(datos)) ==
          "# Transcripción de la reunión\n\n"
          "Vista agrupada para lectura. Consultá el original para los límites de cada fragmento.\n\n"
          "**SPEAKER_00**  \n00:00:00.000 – 00:00:01.000\n\n\\_ojo\\_ con \\*esto\\* \\[1\\] a_b\n\n---\n");
}

TEST_CASE("copia con formato sin interpretar el texto transcripto") {
    const json datos = {{"segments", {fila(0.0, 1.0, "SPEAKER_00", "<b>a</b> & \"b\" 'c'\nd")}}};

    CHECK(taqui::flujo::a_html(taqui::flujo::leer(datos)) ==
          "<h1>Transcripción de la reunión</h1>\n"
          "<p>Vista agrupada para lectura. Consultá el original para los límites de cada fragmento.</p>\n"
          "<p><b>SPEAKER_00</b><br>00:00:00.000 – 00:00:01.000</p>\n"
          "<p>&lt;b&gt;a&lt;/b&gt; &amp; &quot;b&quot; &#x27;c&#x27;<br>d</p><hr>");
}

TEST_CASE("no muestra una transcripción que no cumple el contrato") {
    CHECK_THROWS_AS(taqui::flujo::leer(json::array()), taqui::flujo::ErrorLectura);
    CHECK_THROWS_AS(taqui::flujo::leer({{"segments", {fila(2.0, 1.0, "A", "Al revés.")}}}), taqui::flujo::ErrorLectura);
    CHECK_THROWS_AS(taqui::flujo::leer_reunion(fs::temp_directory_path() / "taqui-no-existe"),
                    taqui::flujo::ErrorLectura);
}
