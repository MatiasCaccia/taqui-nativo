// Lo que pasa con una grabación pedida desde la ventana: los niveles que va contando, el consentimiento y cómo queda en
// la lista de reuniones.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>


#include "banco.h"
#include <sstream>

#include "flujo/etapas.h"
#include "flujo/grabacion.h"
#include "flujo/reuniones.h"

using namespace banco;
using Catch::Matchers::ContainsSubstring;
using taqui::flujo::guardar_en_la_lista;

namespace {

constexpr const char* informe = R"({"estado":"completa","pruebas":[{"prueba":"sin pérdidas","ok":true},
    {"prueba":"ambas fuentes registran señal","ok":false}]})";

}  // namespace

TEST_CASE("Una grabación queda en la lista sin procesar, con su reporte, y después no se vuelve a importar", "[grabacion]") {
    Banco b("grabada");
    exigir_ffmpeg(b);
    escribir(b.raiz / "charla.json", informe);
    guardar_en_la_lista(b.reunion, b.fuente, b.raiz / "charla.json");

    const auto reuniones = taqui::flujo::listar_reuniones(b.raiz);
    REQUIRE(reuniones.size() == 1);
    CHECK(reuniones[0].estado == taqui::flujo::Estado::sin_transcripcion);
    CHECK(reuniones[0].reanudable);
    CHECK(reuniones[0].nombre == "charla");
    CHECK(b.estado().at("estado") == "pendiente");
    CHECK(leer(b.reunion / "captura.json") == informe);
    CHECK(b.pedidos.empty());

    b.opciones.fuentes.clear();
    const auto p = correr(b);
    CHECK(p.reutilizadas == Etapas{"preparar"});
    CHECK(p.ejecutadas == Etapas{"voces", "transcribir", "asociar"});
}

TEST_CASE("Si la grabación no se puede importar, la reunión queda para reintentar", "[grabacion]") {
    Banco b("grabada-mal");
    exigir_ffmpeg(b);
    escribir(b.fuente, "esto no es audio");
    escribir(b.raiz / "charla.json", informe);
    bool fallo = false;
    try {
        guardar_en_la_lista(b.reunion, b.fuente, b.raiz / "charla.json");
    } catch (const std::runtime_error&) {
        fallo = true;
    }
    CHECK(fallo);
    const auto reuniones = taqui::flujo::listar_reuniones(b.raiz);
    REQUIRE(reuniones.size() == 1);
    CHECK(reuniones[0].estado == taqui::flujo::Estado::fallida);
    CHECK(reuniones[0].reanudable);
}

TEST_CASE("Los niveles van y vuelven por una línea", "[grabacion]") {
    taqui::audio::Niveles n;
    n.segundos = 761.25;
    n.rms[0] = 0.1;  // −20 dBFS
    n.pico[0] = 1.0;
    n.rms[1] = 0.0;  // silencio digital
    n.pico[1] = 0.5;
    n.entrada_rms[1] = 0.1;
    n.entrada_pico[1] = 1.0;
    n.saturadas = 7;
    const std::string linea = taqui::flujo::linea_de_niveles(n);
    CHECK(linea == "Nivel: 761250 -200 0 -1200 -60 -1200 -1200 -200 0 7");
    const auto leidos = taqui::flujo::entender_niveles(linea);
    REQUIRE(leidos.has_value());
    CHECK(leidos->segundos == 761.25);
    CHECK(leidos->rms_dbfs[0] == -20.0);
    CHECK(leidos->pico_dbfs[0] == 0.0);
    CHECK(leidos->rms_dbfs[1] == -120.0);
    CHECK(leidos->pico_dbfs[1] == -6.0);
    CHECK(leidos->entrada_rms_dbfs[1] == -20.0);
    CHECK(leidos->saturadas == 7);
    for (const char* otra : {"Grabando en x.", "Nivel: 1 2 3", "Nivel: 1 2 3 4 5 6 7 8 9 diez", "Nivel: 1 2 3 4 5 6 7 8 9 10 11"})
        CHECK_FALSE(taqui::flujo::entender_niveles(otra).has_value());
}

TEST_CASE("El consentimiento anota el texto que se mostró y cuándo se confirmó", "[grabacion]") {
    const json c = taqui::flujo::consentimiento("2026-12-05T10:00:00");
    CHECK(c.at("aviso_confirmado") == true);
    CHECK(c.at("confirmado") == "2026-12-05T10:00:00");
    CHECK_THAT(c.at("texto").get<std::string>(), ContainsSubstring("Si alguien no está de acuerdo, no grabes."));
}

TEST_CASE("De una reunión grabada se avisa qué pruebas no pasaron", "[grabacion]") {
    Banco b("avisos");
    fs::create_directories(b.reunion);
    CHECK(taqui::flujo::avisos_de_captura(b.reunion).empty());
    escribir(b.reunion / "captura.json", informe);
    const auto avisos = taqui::flujo::avisos_de_captura(b.reunion);
    REQUIRE(avisos.size() == 1);
    CHECK_THAT(avisos[0], ContainsSubstring("ambas fuentes registran señal"));
}

TEST_CASE("Los cambios del mezclador van y vuelven por una línea", "[grabacion]") {
    const std::string linea = taqui::flujo::linea_de_orden({1, {-6.5, true}});
    CHECK(linea == "sistema -65 1");
    const auto orden = taqui::flujo::entender_orden(linea);
    REQUIRE(orden.has_value());
    CHECK(orden->fuente == 1);
    CHECK(orden->control == taqui::audio::Control{-6.5, true});
    CHECK(taqui::flujo::entender_orden("mic 0 0")->fuente == 0);
    for (const char* otra : {"", "mic", "mic 0", "mic 0 2", "otra 0 0", "mic 0 0 0"})
        CHECK_FALSE(taqui::flujo::entender_orden(otra).has_value());
}

TEST_CASE("La elección de equipos en plena grabación va y viene por una línea", "[grabacion]") {
    const std::string linea = taqui::flujo::linea_de_equipos("usb", "hdmi.monitor");
    CHECK(linea == "equipos usb\thdmi.monitor");
    const auto equipos = taqui::flujo::entender_equipos(linea);
    REQUIRE(equipos.has_value());
    CHECK(equipos->at(0) == "usb");
    CHECK(equipos->at(1) == "hdmi.monitor");
    // Vacíos los dos: volver a seguir a los predeterminados.
    const auto automaticos = taqui::flujo::entender_equipos(taqui::flujo::linea_de_equipos("", ""));
    REQUIRE(automaticos.has_value());
    CHECK(automaticos->at(0).empty());
    CHECK(automaticos->at(1).empty());
    // Una sola elección no vale: se piden los dos o ninguno.
    for (const char* otra : {"", "equipos", "equipos usb", "equipos usb\t", "equipos \thdmi", "mic 0 0", "equipos a\tb\tc"})
        CHECK_FALSE(taqui::flujo::entender_equipos(otra).has_value());
}

TEST_CASE("Los cambios de dispositivo van y vienen por una línea", "[grabacion]") {
    const std::string linea = taqui::flujo::linea_de_fuente(1, "Monitor de parlantes");
    CHECK(linea == "Fuente: sistema en Monitor de parlantes");
    const auto leida = taqui::flujo::entender_fuente(linea);
    REQUIRE(leida.has_value());
    CHECK(leida->fuente == 1);
    CHECK(leida->dispositivo == "Monitor de parlantes");
    CHECK(taqui::flujo::linea_de_fuente(0, "") == "Fuente: mic sin dispositivo");
    CHECK(taqui::flujo::entender_fuente("Fuente: mic sin dispositivo")->dispositivo.empty());
    for (const char* otra : {"", "Fuente:", "Fuente: otra en x", "Fuente: mic x", "Fuente: mic en "})
        CHECK_FALSE(taqui::flujo::entender_fuente(otra).has_value());
}

TEST_CASE("De una reunión grabada se avisa cuánto faltó una fuente", "[grabacion]") {
    Banco b("avisos-de-relleno");
    fs::create_directories(b.reunion);
    escribir(b.reunion / "captura.json",
             R"({"estado":"completa","pruebas":[],"fuentes":{"mic":{"relleno_s":75.4},"sistema":{"relleno_s":0.12}}})");
    const auto avisos = taqui::flujo::avisos_de_captura(b.reunion);
    REQUIRE(avisos.size() == 1);
    CHECK_THAT(avisos[0], ContainsSubstring("Durante 75 s no hubo audio del micrófono"));
}

TEST_CASE("La previa y la lista en JSON solo aceptan lo que les toca, y se rechaza antes de tocar el audio", "[grabacion]") {
    const auto codigo = [](std::vector<std::string> pedido) {
        std::ostringstream salida, errores;
        return taqui::flujo::correr_etapa(pedido, salida, errores);
    };
    // Los mismos que sobran en cualquier otra etapa de captura o que no son de ella.
    CHECK(codigo({"previa", "--salida", "x"}) == 2);
    CHECK(codigo({"previa", "--reunion", "x"}) == 2);
    CHECK(codigo({"previa", "--niveles"}) == 2);
    CHECK(codigo({"previa", "--tono"}) == 2);
    CHECK(codigo({"previa", "--json"}) == 2);
    CHECK(codigo({"previa", "--mic", "a"}) == 2);       // los dos o ninguno
    CHECK(codigo({"previa", "--sistema", "a.monitor"}) == 2);
    CHECK(codigo({"dispositivos", "--duracion", "1"}) == 2);
    CHECK(codigo({"dispositivos", "--json", "--mic", "a"}) == 2);
    CHECK(codigo({"grabar", "--salida", "x", "--json"}) == 2);
    CHECK(codigo({"procesar", "--reunion", "x", "--json"}) == 2);
    CHECK(codigo({"instalar", "--json"}) == 2);
}
