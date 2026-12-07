// Lo que la captura calcula sin tocar ningún dispositivo: la mezcla, el WAV que se escribe mientras se graba y las
// cinco pruebas del reporte, que salen de src/captura/captura.py.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/medicion.h"
#include "audio/mezcla.h"
#include "audio/remuestreo.h"
#include "audio/wav.h"

namespace fs = std::filesystem;
using Catch::Approx;
using nlohmann::json;
using taqui::audio::ErrorAudio;
using taqui::audio::FuenteMedida;
using taqui::audio::Mezcla;
using taqui::audio::TonoMedido;

namespace {

constexpr double pi = 3.14159265358979323846;

std::vector<float> con_tono(std::uint32_t hz, double total_s, double desde_s, double tono_s, double frecuencia = 1000.0) {
    std::vector<float> x(static_cast<std::size_t>(total_s * hz), 0.0F);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / hz;
        if (t >= desde_s && t < desde_s + tono_s) x[i] = static_cast<float>(0.3 * std::sin(2 * pi * frecuencia * t + 0.1));
    }
    return x;
}

std::vector<float> parejo(std::size_t n, float valor) { return std::vector<float>(n, valor); }

/// Dos fuentes que grabaron bien durante 10 s.
std::vector<FuenteMedida> sanas() {
    FuenteMedida mic;
    mic.nombre = "mic";
    mic.dispositivo = "micrófono";
    mic.hz = 48000;
    mic.cuadros = 480000;
    mic.reloj_s = 10.0;
    mic.rms = 0.1;
    mic.pico = 0.5;
    FuenteMedida sistema = mic;
    sistema.nombre = "sistema";
    sistema.dispositivo = "monitor";
    return {mic, sistema};
}

json pruebas(const std::vector<FuenteMedida>& fuentes, std::uint64_t muestras = 160000,
             std::optional<TonoMedido> tono = std::nullopt) {
    return taqui::audio::pruebas_de_captura(fuentes, 10.0, -60.0, muestras, 0, tono);
}

std::vector<bool> resultados(const json& p) {
    std::vector<bool> r;
    for (const auto& una : p) r.push_back(una.at("ok").get<bool>());
    return r;
}

}  // namespace

TEST_CASE("La mezcla espera a que las fuentes estén alineadas y suma sin ganancia", "[captura]") {
    Mezcla m(2);
    m.agregar(0, parejo(320, 0.25F));
    m.agregar(1, parejo(320, 0.5F));
    CHECK(m.sacar().empty());
    m.alinear({0, 160});  // la segunda arrancó 10 ms después
    const auto primero = m.sacar();
    REQUIRE(primero.size() == 320);
    CHECK(primero[0] == 0.25F);
    CHECK(primero[160] == 0.75F);
    const auto resto = m.sacar(true);
    REQUIRE(resto.size() == 160);
    CHECK(resto[0] == 0.5F);
    CHECK(m.saturadas() == 0);
}

TEST_CASE("El nivel de cada fuente se mide antes de sumar", "[captura]") {
    Mezcla m(2);
    m.alinear({0, 160});
    m.agregar(0, parejo(320, 0.25F));
    m.agregar(1, parejo(320, 0.5F));
    m.sacar(true);
    CHECK(m.rms(0) == Approx(0.25 * std::sqrt(320.0 / 480.0)));
    CHECK(m.rms(1) == Approx(0.5 * std::sqrt(320.0 / 480.0)));
    CHECK(m.pico(0) == 0.25F);
    CHECK(m.pico(1) == 0.5F);
    CHECK(m.comienzo(1).size() == 480);
}

TEST_CASE("Lo que satura se recorta y se cuenta", "[captura]") {
    Mezcla m(2);
    m.alinear({0, 0});
    m.agregar(0, {0.8F, -0.8F, 0.1F});
    m.agregar(1, {0.8F, -0.8F, 0.1F});
    const auto x = m.sacar();
    CHECK(x == std::vector<float>{1.0F, -1.0F, 0.2F});
    CHECK(m.saturadas() == 2);
}

TEST_CASE("Una fuente atrasada más de un segundo no frena la escritura", "[captura]") {
    Mezcla m(2);
    m.alinear({0, 0});
    m.agregar(0, parejo(40000, 0.25F));
    CHECK(m.sacar().size() == 24000);  // la otra se completa con silencio; queda un segundo de margen
    CHECK(m.rellenadas(1) == 24000);
    m.agregar(1, parejo(30000, 0.5F));  // lo que llega tarde para lo ya escrito se descarta
    const auto x = m.sacar();
    REQUIRE(x.size() == 6000);
    CHECK(x[0] == 0.75F);
}

TEST_CASE("El WAV se puede leer mientras se graba y no pisa otro", "[captura]") {
    const fs::path carpeta = fs::temp_directory_path() / "taqui-captura-wav";
    fs::remove_all(carpeta);
    fs::create_directories(carpeta);
    const fs::path ruta = carpeta / "grabacion.wav";
    {
        taqui::audio::EscritorWav wav(ruta);
        wav.escribir({0.5F, -0.5F});
        CHECK(taqui::audio::verificar_wav(ruta) == 2);
        wav.escribir({1.5F, 0.0F, -1.5F});
        CHECK(taqui::audio::verificar_wav(ruta) == 5);
        wav.asegurar();
        CHECK(wav.muestras() == 5);
    }
    const auto x = taqui::audio::leer_muestras(ruta);
    REQUIRE(x.size() == 5);
    CHECK(x[0] == Approx(0.5F).margin(0.001));
    CHECK(x[2] == Approx(1.0F).margin(0.001));
    CHECK(x[4] == Approx(-1.0F).margin(0.001));
    CHECK_THROWS_AS(taqui::audio::EscritorWav(ruta), ErrorAudio);
    CHECK(taqui::audio::verificar_wav(ruta) == 5);
    fs::remove_all(carpeta);
}

TEST_CASE("El tono de prueba se encuentra donde está, y otro sonido no cuenta", "[captura]") {
    const auto hallado = taqui::audio::inicio_del_tono(con_tono(16000, 3.0, 1.2, 0.5), 3.0);
    REQUIRE(hallado);
    CHECK(*hallado == Approx(1.2).margin(0.011));
    CHECK_FALSE(taqui::audio::inicio_del_tono(con_tono(16000, 3.0, 1.2, 0.5, 500.0), 3.0));
    CHECK_FALSE(taqui::audio::inicio_del_tono(con_tono(16000, 3.0, 1.2, 0.05), 3.0));  // muy corto
    CHECK_FALSE(taqui::audio::inicio_del_tono(con_tono(16000, 3.0, 1.2, 0.5), 1.0));   // fuera de lo que se mira
    CHECK_FALSE(taqui::audio::inicio_del_tono(parejo(48000, 0.0F), 3.0));
}

TEST_CASE("Un hueco en el tono baja la continuidad", "[captura]") {
    auto x = con_tono(48000, 3.0, 1.0, 0.5);
    CHECK(taqui::audio::continuidad_del_tono(x, 48000, 1.0) >= 0.99);
    for (std::size_t i = 57600; i < 57600 + 960; ++i) x[i] = 0.0F;  // 20 ms en cero
    CHECK(taqui::audio::continuidad_del_tono(x, 48000, 1.0) == Approx(0.933).margin(0.005));
}

TEST_CASE("Al pasar a 16 kHz no se pierde audio y el tono sigue ahí", "[captura]") {
    taqui::audio::Remuestreo r(48000);
    const auto x = con_tono(48000, 2.0, 0.5, 0.5);
    std::vector<float> y;
    for (std::size_t i = 0; i < x.size(); i += 960) {  // de a 20 ms, como llega
        const auto parte = r.pasar({x.begin() + static_cast<std::ptrdiff_t>(i), x.begin() + static_cast<std::ptrdiff_t>(i + 960)});
        y.insert(y.end(), parte.begin(), parte.end());
    }
    CHECK(y.size() >= 31998);
    CHECK(y.size() <= 32000);
    const auto inicio = taqui::audio::inicio_del_tono(y, 2.0);
    REQUIRE(inicio);
    CHECK(*inicio == Approx(0.5).margin(0.011));
}

// Con números subnormales el filtro tarda decenas de veces más: medido, 14 % de un núcleo contra 2 % grabando.
TEST_CASE("El silencio que sigue a un sonido queda en cero y no en restos diminutos", "[captura]") {
    taqui::audio::Remuestreo r(48000);
    r.pasar(con_tono(48000, 0.5, 0.0, 0.5));
    std::vector<float> cola;
    for (int i = 0; i < 100; ++i) cola = r.pasar(std::vector<float>(960, 0.0F));
    REQUIRE_FALSE(cola.empty());
    for (const float v : cola) CHECK(v == 0.0F);
    const auto otra_vez = r.pasar(con_tono(48000, 0.5, 0.0, 0.5));
    CHECK(taqui::audio::inicio_del_tono(otra_vez, 0.5).has_value());
}

TEST_CASE("Las pruebas del reporte son las de la app actual", "[captura]") {
    const json p = pruebas(sanas());
    REQUIRE(p.size() == 4);
    CHECK(p[0].at("prueba") == "ambas fuentes registran señal");
    CHECK(p[1].at("prueba") == "sin pérdidas");
    CHECK(p[2].at("prueba") == "sin desincronización");
    CHECK(p[3].at("prueba") == "salida procesable (mono, 16 kHz, PCM 16)");
    CHECK(resultados(p) == std::vector<bool>{true, true, true, true});
    CHECK(p[0].at("detalle").at("mic") == -20.0);
}

TEST_CASE("Cada problema hace fallar su prueba", "[captura]") {
    auto f = sanas();
    SECTION("una fuente muda") {
        f[0].rms = 0.0;
        const json p = pruebas(f);
        CHECK(resultados(p) == std::vector<bool>{false, true, true, true});
        CHECK(p[0].at("detalle").at("mic").is_null());
    }
    SECTION("faltan muestras en una fuente") {
        f[1].cuadros = 475000;  // 104 ms; se toleran 60
        CHECK(resultados(pruebas(f)) == std::vector<bool>{true, false, false, true});
    }
    SECTION("faltan lo mismo en las dos") {
        f[0].cuadros = f[1].cuadros = 475000;
        CHECK(resultados(pruebas(f)) == std::vector<bool>{true, false, true, true});
    }
    SECTION("se desbordó la cola") {
        f[0].desbordes = 480;
        CHECK(resultados(pruebas(f)) == std::vector<bool>{true, false, true, true});
    }
    SECTION("una fuente faltó dos segundos y se rellenó: se perdió audio, pero las pistas siguen juntas") {
        f[0].cuadros = 384000;
        f[0].rellenos = 96000;
        CHECK(resultados(pruebas(f)) == std::vector<bool>{true, false, true, true});
        CHECK(taqui::audio::informe_de_fuente(f[0]).at("relleno_s") == 2.0);
    }
    SECTION("no quedó audio") { CHECK(resultados(pruebas(f, 0)) == std::vector<bool>{true, true, true, false}); }
}

TEST_CASE("Con tono de prueba hay una quinta prueba", "[captura]") {
    const auto quinta = [](std::optional<double> en_sistema, double continuidad) {
        TonoMedido t;
        t.enviado_s = 1.0;
        t.en_sistema_s = en_sistema;
        t.continuidad = continuidad;
        const json p = pruebas(sanas(), 160000, t);
        REQUIRE(p.size() == 5);
        CHECK(p[4].at("prueba") == "tono de prueba capturado como audio del sistema");
        return p[4].at("ok").get<bool>();
    };
    CHECK(quinta(1.08, 1.0));
    CHECK_FALSE(quinta(std::nullopt, 0.0));
    CHECK_FALSE(quinta(1.7, 1.0));
    CHECK_FALSE(quinta(1.08, 0.9));
}

TEST_CASE("El informe de cada fuente usa los nombres del de la app actual", "[captura]") {
    auto f = sanas()[0];
    f.desfase_s = 0.01234;
    const json j = taqui::audio::informe_de_fuente(f);
    CHECK(j.at("fs_original_hz") == 48000);
    CHECK(j.at("muestras") == 480000);
    CHECK(j.at("duracion_muestras_s") == 10.0);
    CHECK(j.at("duracion_reloj_s") == 10.0);
    CHECK(j.at("faltante_s") == 0.0);
    CHECK(j.at("relleno_s") == 0.0);
    CHECK(j.at("overflows") == 0);
    CHECK(j.at("desfase_inicio_s") == 0.0123);
    CHECK(j.at("rms_dbfs") == -20.0);
    CHECK(j.at("pico_dbfs") == -6.0);
    CHECK(j.at("dispositivo") == "micrófono");
}

namespace {

/// Dos fuentes ya alineadas con un valor constante cada una.
std::vector<float> sacar_constantes(Mezcla& m, float mic, float sistema, std::size_t cuantas) {
    m.agregar(0, std::vector<float>(cuantas, mic));
    m.agregar(1, std::vector<float>(cuantas, sistema));
    return m.sacar();
}

}  // namespace

TEST_CASE("El volumen va de silencio a +12 dB, y en 0 dB no toca nada", "[captura][mezclador]") {
    using taqui::audio::ganancia_de;
    CHECK(ganancia_de({0.0, false}) == 1.0F);
    CHECK(ganancia_de({12.0, false}) == Approx(3.9811).epsilon(0.001));
    CHECK(ganancia_de({-6.0, false}) == Approx(0.5012).epsilon(0.001));
    CHECK(ganancia_de({40.0, false}) == ganancia_de({12.0, false}));
    CHECK(ganancia_de({-60.0, false}) == 0.0F);
    CHECK(ganancia_de({0.0, true}) == 0.0F);
}

TEST_CASE("Cada volumen cambia solo la amplitud de su fuente, y silenciar conserva la duración", "[captura][mezclador]") {
    Mezcla m(2);
    m.alinear({0, 0});
    m.ajustar(0, 2.0F);  // antes de escribir nada vale desde la primera muestra
    m.ajustar(1, 0.0F);
    const auto salida = sacar_constantes(m, 0.1F, 0.4F, 800);
    REQUIRE(salida.size() == 800);
    CHECK(salida.front() == Approx(0.2F));
    CHECK(salida.back() == Approx(0.2F));
    // Las fuentes se miden antes del volumen.
    CHECK(m.rms(0) == Approx(0.1).epsilon(0.001));
    CHECK(m.pico(1) == Approx(0.4F));
}

TEST_CASE("Cambiar el volumen mientras se graba no produce saltos", "[captura][mezclador]") {
    Mezcla m(2);
    m.alinear({0, 0});
    sacar_constantes(m, 0.8F, 0.0F, 100);
    m.ajustar(0, 0.0F);
    const auto salida = sacar_constantes(m, 0.8F, 0.0F, 400);
    REQUIRE(salida.size() == 400);
    float mayor = 0.8F - salida.front();
    for (std::size_t i = 1; i < salida.size(); ++i) mayor = std::max(mayor, std::fabs(salida[i] - salida[i - 1]));
    CHECK(mayor <= 0.8F / 160 * 1.01F);  // una rampa de 10 ms
    CHECK(salida[50] > 0.4F);
    CHECK(salida[161] == 0.0F);
    CHECK(salida.back() == 0.0F);
}

TEST_CASE("El tramo medido dice lo que quedó grabado, lo que llegó y si la mezcla saturó", "[captura][mezclador]") {
    Mezcla m(2);
    m.alinear({0, 0});
    m.ajustar(1, 0.0F);
    sacar_constantes(m, 0.5F, 0.25F, 160);
    auto n = m.tramo();
    CHECK(n.segundos == Approx(0.01));
    CHECK(n.rms[0] == Approx(0.5));
    CHECK(n.rms[1] == 0.0);
    CHECK(n.entrada_rms[1] == Approx(0.25));
    CHECK(n.entrada_pico[1] == Approx(0.25));
    CHECK(n.saturadas == 0);
    m.ajustar(0, 3.0F);
    sacar_constantes(m, 0.5F, 0.25F, 400);
    n = m.tramo();
    CHECK(n.pico[0] == Approx(1.5));
    CHECK(n.entrada_pico[0] == Approx(0.5));
    CHECK(n.saturadas > 200);
    CHECK(m.saturadas() == n.saturadas);
    CHECK(m.tramo().rms[0] == 0.0);  // ya se contó
}
