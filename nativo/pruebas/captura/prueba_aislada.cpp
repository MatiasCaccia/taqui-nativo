// La captura de verdad contra un PipeWire privado (ver aislado.sh): nunca contra el micrófono ni la salida reales.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/captura.h"
#include "audio/huella.h"
#include "audio/wav.h"
#include "flujo/etapas.h"
#include "flujo/grabacion.h"

namespace fs = std::filesystem;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;

namespace {

struct Banco {
    fs::path carpeta, registro;
    explicit Banco(const char* nombre) : carpeta(fs::path("/tmp") / nombre / "grabaciones"), registro(fs::path("/tmp") / nombre / "registro.jsonl") {
        // Fuera del aislamiento no se corre: grabaría de verdad.
        REQUIRE(std::string(std::getenv("XDG_RUNTIME_DIR") ? std::getenv("XDG_RUNTIME_DIR") : "") == "/tmp/rt");
        fs::remove_all(carpeta.parent_path());
        setenv("MIA_REGISTRO_GRABACIONES", registro.c_str(), 1);
    }
    fs::path buscar(const char* extension) const {
        if (fs::is_directory(carpeta))
            for (const auto& e : fs::directory_iterator(carpeta))
                if (e.path().extension() == extension && e.path().filename().string().front() != '.') return e.path();
        return {};
    }
    json informe() const {
        std::ifstream archivo(buscar(".json"));
        return json::parse(archivo, nullptr, false);
    }
    std::string anotado() const {
        std::ifstream archivo(registro);
        return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
    }
    std::vector<std::string> grabar(std::vector<std::string> mas = {}) const {
        std::vector<std::string> a{"grabar", "--salida", carpeta.string()};
        a.insert(a.end(), mas.begin(), mas.end());
        return a;
    }
};

/// La etapa en otro proceso, para poder cortarlo desde afuera. Con `dicho`, lo que cuenta queda en ese archivo.
pid_t lanzar(std::vector<std::string> argumentos, const fs::path& dicho = {}) {
    argumentos.insert(argumentos.begin(), TAQUI_ETAPAS);
    std::vector<char*> punteros;
    for (auto& a : argumentos) punteros.push_back(a.data());
    punteros.push_back(nullptr);
    const pid_t hijo = fork();
    if (hijo == 0) {
        if (!dicho.empty() && std::freopen(dicho.c_str(), "w", stdout) == nullptr) _exit(126);
        execv(TAQUI_ETAPAS, punteros.data());
        _exit(127);
    }
    return hijo;
}

double reloj() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void esperar(double segundos) { std::this_thread::sleep_for(std::chrono::duration<double>(segundos)); }

/// Cuándo se tomó la primera muestra, según lo anota la grabación en curso.
double esperar_el_arranque(const Banco& b) {
    for (int i = 0; i < 200; ++i, esperar(0.05)) {
        if (b.buscar(".json").empty()) continue;
        const json j = b.informe();
        if (j.is_object() && j.contains("reloj_inicio_s")) return j.at("reloj_inicio_s").get<double>();
    }
    FAIL("la grabación no arrancó");
    return 0;
}

/// Corre pactl y devuelve lo que dijo, sin el salto final.
std::string pactl(const std::string& pedido) {
    FILE* tubo = popen(("pactl " + pedido).c_str(), "r");
    REQUIRE(tubo != nullptr);
    std::string dicho;
    char tanda[512];
    while (const auto n = std::fread(tanda, 1, sizeof tanda, tubo)) dicho.append(tanda, n);
    REQUIRE(pclose(tubo) == 0);
    while (!dicho.empty() && dicho.back() == '\n') dicho.pop_back();
    return dicho;
}

/// El número del módulo que creó un dispositivo, para sacarlo.
std::string modulo_de(const std::string& marca) {
    std::istringstream lineas(pactl("list short modules"));
    for (std::string linea; std::getline(lineas, linea);)
        if ((linea + " ").find(marca + " ") != std::string::npos) return linea.substr(0, linea.find('\t'));
    FAIL("no hay un módulo con " << marca);
    return {};
}

/// Deja los dispositivos como los arma dentro.sh. Las pruebas corren en orden aleatorio: las que sacan alguno lo
/// reponen al salir, aunque fallen.
void reponer() {
    const int r = std::system(R"sh(
        for s in auriculares parlantes micro; do
            pactl list short sinks | grep -qP "\t$s\t" ||
                pactl load-module module-null-sink sink_name=$s rate=48000 channels=2 sink_properties=device.description=$s > /dev/null
        done
        sleep 0.3
        pactl list short sources | grep -qP "\tmicrofono\t" ||
            pactl load-module module-remap-source source_name=microfono master=micro.monitor source_properties=device.description=microfono > /dev/null
        pactl unload-module module-loopback 2> /dev/null
        pactl set-default-sink auriculares && pactl set-default-source microfono &&
        pactl load-module module-loopback source=auriculares.monitor sink=micro latency_msec=60 > /dev/null && sleep 0.5
    )sh");
    if (r != 0) std::fputs("no se pudieron reponer los dispositivos de prueba\n", stderr);
}

struct AlSalirSeReponen {
    ~AlSalirSeReponen() { reponer(); }
};

/// 20 s de un tono, para hacerlo sonar en una salida.
fs::path tono_largo() {
    const fs::path ruta = "/tmp/tono-largo.wav";
    if (fs::exists(ruta)) return ruta;
    std::vector<float> y(20 * 16000);
    for (std::size_t i = 0; i < y.size(); ++i)
        y[i] = static_cast<float>(0.3 * std::sin(6.283185307179586 * 440 * static_cast<double>(i) / 16000));
    taqui::audio::EscritorWav(ruta).escribir(y);
    return ruta;
}

/// Un tono que suena en esa salida hasta que se lo mate.
struct Sonando {
    pid_t hijo;
    explicit Sonando(const char* salida) {
        const std::string wav = tono_largo().string();
        hijo = fork();
        if (hijo == 0) {
            execlp("pw-play", "pw-play", "--target", salida, wav.c_str(), static_cast<char*>(nullptr));
            _exit(127);
        }
    }
    ~Sonando() {
        kill(hijo, SIGKILL);
        waitpid(hijo, nullptr, 0);
    }
};

/// Nivel de un tramo del WAV, en dBFS.
double nivel(const std::vector<float>& muestras, double desde_s, double hasta_s) {
    const auto a = static_cast<std::size_t>(desde_s * 16000);
    const auto b = std::min(muestras.size(), static_cast<std::size_t>(hasta_s * 16000));
    REQUIRE(a < b);
    double suma2 = 0;
    for (std::size_t i = a; i < b; ++i) suma2 += static_cast<double>(muestras[i]) * muestras[i];
    return 10 * std::log10(suma2 / static_cast<double>(b - a) + 1e-12);
}

/// Corta bien una grabación lanzada aparte; falla si no termina en 10 s.
void terminar(pid_t hijo) {
    REQUIRE(kill(hijo, SIGINT) == 0);
    int estado = 0;
    for (int i = 0; i < 200; ++i, esperar(0.05))
        if (waitpid(hijo, &estado, WNOHANG) == hijo) {
            CHECK((WIFEXITED(estado) && WEXITSTATUS(estado) == 0));
            return;
        }
    kill(hijo, SIGKILL);
    waitpid(hijo, &estado, 0);
    FAIL("la grabación no terminó");
}

std::string contenido(const fs::path& ruta) {
    std::ifstream archivo(ruta);
    return {std::istreambuf_iterator<char>(archivo), std::istreambuf_iterator<char>()};
}

const json* interrupcion(const json& informe, const char* fuente) {
    for (const auto& i : informe.at("interrupciones"))
        if (i.at("fuente") == fuente) return &i;
    return nullptr;
}

}  // namespace

TEST_CASE("Se listan los micrófonos y los monitores de las salidas") {
    Banco b("lista");
    std::ostringstream salida, errores;
    REQUIRE(taqui::flujo::correr_etapa({"dispositivos"}, salida, errores) == 0);
    CHECK_THAT(salida.str(), ContainsSubstring("microfono"));
    CHECK_THAT(salida.str(), ContainsSubstring("auriculares.monitor"));
}

TEST_CASE("Graba micrófono y sistema, y el tono de prueba pasa las cinco pruebas") {
    Banco b("tono");
    std::ostringstream salida, errores;
    const int r = taqui::flujo::correr_etapa(b.grabar({"--duracion", "5", "--tono"}), salida, errores);
    INFO(salida.str() << errores.str());
    REQUIRE(r == 0);
    const json j = b.informe();
    INFO(j.dump(2));
    CHECK(j.at("estado") == "completa");
    CHECK(j.at("consentimiento").is_null());
    REQUIRE(j.at("pruebas").size() == 5);
    for (const auto& p : j.at("pruebas")) {
        INFO(p.dump());
        CHECK(p.at("ok") == true);
    }
    CHECK(j.at("fuentes").at("mic").at("fs_original_hz") == 48000);
    const fs::path wav = b.buscar(".wav");
    CHECK(j.at("archivo") == wav.filename().string());
    const double largo = static_cast<double>(taqui::audio::verificar_wav(wav)) / 16000.0;
    CHECK(largo > 4.7);
    CHECK(largo < 5.3);
    CHECK(j.at("sha256_wav") == taqui::audio::sha256_de(wav));
    CHECK_THAT(b.anotado(), ContainsSubstring(wav.string()));
    CHECK_THAT(salida.str(), ContainsSubstring("[OK] sin pérdidas"));
}

TEST_CASE("Si el proceso muere, se pierde a lo sumo un cuarto de segundo y el WAV se lee") {
    for (const double cuanto : {1.0, 1.73, 2.41}) {
        Banco b("muerte");
        const pid_t hijo = lanzar(b.grabar());
        const double arranque = esperar_el_arranque(b);
        esperar(cuanto);
        const double corte = reloj();
        REQUIRE(kill(hijo, SIGKILL) == 0);
        waitpid(hijo, nullptr, 0);
        const double guardado = static_cast<double>(taqui::audio::verificar_wav(b.buscar(".wav"))) / 16000.0;
        const double perdido = corte - arranque - guardado;
        std::printf("cortado a los %.2f s: se perdieron %.3f s\n", corte - arranque, perdido);
        CHECK(perdido <= 0.25);
        CHECK(b.informe().at("estado").get<std::string>().rfind("grabando", 0) == 0);
        CHECK(b.anotado().empty());  // sin terminar, no se anota
    }
}

TEST_CASE("Ctrl+C termina bien la grabación") {
    Banco b("corte");
    const pid_t hijo = lanzar(b.grabar());
    esperar_el_arranque(b);
    esperar(1.2);
    REQUIRE(kill(hijo, SIGINT) == 0);
    int estado = 0;
    waitpid(hijo, &estado, 0);
    CHECK((WIFEXITED(estado) && WEXITSTATUS(estado) == 0));
    CHECK(b.informe().at("estado") == "completa");
    CHECK_FALSE(b.anotado().empty());
}

TEST_CASE("Se pueden elegir los dispositivos; los dos o ninguno") {
    Banco b("manual");
    std::ostringstream salida, errores;
    CHECK(taqui::flujo::correr_etapa(b.grabar({"--mic", "microfono"}), salida, errores) == 2);
    REQUIRE(taqui::flujo::correr_etapa(
                b.grabar({"--mic", "microfono", "--sistema", "parlantes.monitor", "--duracion", "1"}), salida, errores) == 0);
    const json j = b.informe();
    CHECK(j.at("modo") == "manual");
    CHECK_THAT(j.at("fuentes").at("sistema").at("dispositivo").get<std::string>(), ContainsSubstring("parlantes"));
    CHECK(j.at("pruebas").at(0).at("ok") == false);  // por esa salida no suena nada
}

TEST_CASE("Un dispositivo que no existe se dice y no deja archivos") {
    Banco b("inexistente");
    std::ostringstream salida, errores;
    CHECK(taqui::flujo::correr_etapa(b.grabar({"--mic", "microfono", "--sistema", "no-esta.monitor", "--duracion", "1"}),
                                     salida, errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("no-esta.monitor"));
    CHECK(b.buscar(".wav").empty());
    CHECK(b.buscar(".json").empty());
}

TEST_CASE("Grabar para la lista cuenta los niveles, anota el consentimiento y deja la reunión sin procesar") {
    Banco b("para-la-lista");
    const fs::path reunion = fs::path("/tmp/para-la-lista/reunion");
    std::ostringstream salida, errores;
    const int r = taqui::flujo::correr_etapa(
        b.grabar({"--duracion", "3", "--reunion", reunion.string(), "--niveles", "--avisado", "2026-12-05T10:00:00"}),
        salida, errores);
    INFO(salida.str() << errores.str());
    REQUIRE(r == 0);
    int niveles = 0;
    std::istringstream lineas(salida.str());
    for (std::string linea; std::getline(lineas, linea);)
        if (linea.starts_with("Nivel: ")) ++niveles;
    CHECK(niveles >= 18);
    CHECK(niveles <= 35);
    const json estado = json::parse(std::ifstream(reunion / "workflow.json"));
    CHECK(estado.at("estado") == "pendiente");
    const json captura = json::parse(std::ifstream(reunion / "captura.json"));
    CHECK(captura.at("consentimiento").at("confirmado") == "2026-12-05T10:00:00");
    CHECK(fs::file_size(reunion / "audio.wav") > 80000);
}

TEST_CASE("Si muere quien pidió grabar, la grabación se termina y queda en la lista") {
    Banco b("huerfana");
    const fs::path reunion = fs::path("/tmp/huerfana/reunion");
    // Un intermediario hace de ventana: lanza la grabación, lee lo que dice y muere sin avisar.
    const pid_t ventana = fork();
    if (ventana == 0) {
        int tubo[2];
        if (pipe(tubo) != 0) _exit(1);
        if (fork() == 0) {
            dup2(tubo[1], 1);
            close(tubo[0]);
            setenv("TAQUI_HIJO", "1", 1);
            const std::string salida = b.carpeta.string(), destino = reunion.string();
            execl(TAQUI_ETAPAS, TAQUI_ETAPAS, "grabar", "--salida", salida.c_str(), "--reunion", destino.c_str(),
                  "--niveles", static_cast<char*>(nullptr));
            _exit(127);
        }
        close(tubo[1]);
        char tanda[512];
        while (read(tubo[0], tanda, sizeof tanda) > 0) {
        }
        _exit(0);
    }
    esperar_el_arranque(b);
    esperar(1.5);
    kill(ventana, SIGKILL);
    waitpid(ventana, nullptr, 0);
    bool guardada = false;
    for (int i = 0; i < 300 && !guardada; ++i, esperar(0.05)) {
        std::ifstream archivo(reunion / "workflow.json");
        const json estado = json::parse(archivo, nullptr, false);
        guardada = estado.is_object() && estado.value("estado", json()) == "pendiente";
    }
    REQUIRE(guardada);
    CHECK(b.informe().at("estado") == "completa");
    CHECK_THAT(b.anotado(), ContainsSubstring(b.buscar(".wav").filename().string()));
    CHECK(static_cast<double>(taqui::audio::verificar_wav(reunion / "audio.wav")) / 16000.0 > 1.0);
}

TEST_CASE("Lo pedido en el mezclador cambia lo grabado y queda anotado, sin tocar las pruebas de cada fuente") {
    Banco b("mezclador");
    int tubo[2];
    REQUIRE(pipe(tubo) == 0);
    const int antes = dup(0);
    dup2(tubo[0], 0);
    const std::string ordenes = "mic 0 1\nsistema -600 0\n";
    REQUIRE(write(tubo[1], ordenes.data(), ordenes.size()) == static_cast<ssize_t>(ordenes.size()));
    std::ostringstream salida, errores;
    const int r = taqui::flujo::correr_etapa(b.grabar({"--duracion", "4", "--tono", "--controles"}), salida, errores);
    dup2(antes, 0);
    close(antes);
    close(tubo[0]);
    close(tubo[1]);
    INFO(salida.str() << errores.str());
    REQUIRE(r == 0);
    const json j = b.informe();
    INFO(j.dump(2));
    // El nivel de cada fuente y el tono se miden antes del volumen. Las de pérdidas no se piden acá: son de la captura.
    CHECK(j.at("pruebas").at(0).at("ok") == true);
    CHECK(j.at("pruebas").at(4).at("ok") == true);
    const json& cambios = j.at("mezclador").at("cambios");
    REQUIRE(cambios.size() == 2);
    CHECK(cambios[0].at("fuente") == "mic");
    CHECK(cambios[0].at("silencio") == true);
    CHECK(cambios[0].at("a_los_s") == 0.0);
    CHECK(cambios[1].at("volumen_db") == -60.0);
    // Las dos fuentes calladas: el WAV dura lo mismo y es silencio.
    std::ifstream wav(b.buscar(".wav"), std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(wav), std::istreambuf_iterator<char>()};
    CHECK(bytes.size() > 44 + 100000);
    CHECK(bytes.find_first_not_of('\0', 44) == std::string::npos);
}

TEST_CASE("Con la grabación en marcha se puede cambiar de equipo y queda anotado el hueco") {
    const AlSalirSeReponen al_salir;
    Banco b("cambio-de-equipo");
    const fs::path dicho = "/tmp/cambio-de-equipo.txt";
    int entrada[2];
    REQUIRE(pipe(entrada) == 0);
    std::vector<std::string> argumentos = b.grabar({"--mic", "microfono", "--sistema", "auriculares.monitor", "--controles"});
    argumentos.insert(argumentos.begin(), TAQUI_ETAPAS);
    std::vector<char*> punteros;
    for (auto& a : argumentos) punteros.push_back(a.data());
    punteros.push_back(nullptr);
    const pid_t hijo = fork();
    if (hijo == 0) {
        dup2(entrada[0], 0);
        close(entrada[0]);
        close(entrada[1]);
        if (std::freopen(dicho.c_str(), "w", stdout) == nullptr) _exit(126);
        execv(TAQUI_ETAPAS, punteros.data());
        _exit(127);
    }
    close(entrada[0]);
    const double arranque = esperar_el_arranque(b);
    esperar(1.0);
    const std::string pedido = taqui::flujo::linea_de_equipos("microfono", "parlantes.monitor") + "\n";
    REQUIRE(write(entrada[1], pedido.data(), pedido.size()) == static_cast<ssize_t>(pedido.size()));
    esperar(1.5);
    double desde = 0, hasta = 0;
    {
        Sonando tono("parlantes");
        desde = reloj() - arranque + 0.5;
        esperar(2.0);
        hasta = reloj() - arranque - 0.2;
    }
    esperar(0.3);
    const double corte = reloj() - arranque;
    terminar(hijo);
    close(entrada[1]);
    const json j = b.informe();
    INFO(j.dump(2) << contenido(dicho));
    CHECK(j.at("estado") == "completa");
    const json* cambio = interrupcion(j, "sistema");
    REQUIRE(cambio != nullptr);
    CHECK(cambio->at("motivo") == "cambio");
    CHECK_THAT(cambio->at("dispositivo").get<std::string>(), ContainsSubstring("parlantes"));
    CHECK(j.at("fuentes").at("sistema").at("relleno_s").get<double>() < 1.0);
    CHECK(interrupcion(j, "mic") == nullptr);
    const auto muestras = taqui::audio::leer_muestras(b.buscar(".wav"));
    CHECK(std::abs(static_cast<double>(muestras.size()) / 16000.0 - corte) < 0.4);
    CHECK(nivel(muestras, desde, hasta) > -30);
    CHECK_THAT(contenido(dicho), ContainsSubstring("Monitor of parlantes"));  // el nombre que le da el servidor
}

TEST_CASE("Si cambia la salida predeterminada, la grabación la sigue y anota el hueco") {
    const AlSalirSeReponen al_salir;
    Banco b("cambio-de-salida");
    const fs::path dicho = "/tmp/cambio-de-salida.txt";
    const pid_t hijo = lanzar(b.grabar(), dicho);
    const double arranque = esperar_el_arranque(b);
    esperar(1.0);
    pactl("set-default-sink parlantes");
    esperar(1.0);
    double desde = 0, hasta = 0;
    {
        // El micrófono no oye a los parlantes: lo que se grabe de este tono entra por el monitor nuevo.
        Sonando tono("parlantes");
        desde = reloj() - arranque + 0.5;
        esperar(2.0);
        hasta = reloj() - arranque - 0.2;
    }
    esperar(0.3);
    const double corte = reloj() - arranque;
    terminar(hijo);
    const json j = b.informe();
    INFO(j.dump(2) << contenido(dicho));
    CHECK(j.at("estado") == "completa");
    const json* cambio = interrupcion(j, "sistema");
    REQUIRE(cambio != nullptr);
    std::printf("cambio de salida: %s\n", cambio->dump().c_str());
    std::printf("cambio de salida, relleno: %.3f s\n", j.at("fuentes").at("sistema").at("relleno_s").get<double>());
    CHECK(cambio->at("motivo") == "cambio");
    CHECK_THAT(cambio->at("dispositivo").get<std::string>(), ContainsSubstring("parlantes"));
    CHECK(j.at("fuentes").at("sistema").at("relleno_s").get<double>() < 1.0);
    CHECK(interrupcion(j, "mic") == nullptr);
    const auto muestras = taqui::audio::leer_muestras(b.buscar(".wav"));
    CHECK(std::abs(static_cast<double>(muestras.size()) / 16000.0 - corte) < 0.4);
    CHECK(nivel(muestras, desde, hasta) > -30);
    CHECK_THAT(contenido(dicho), ContainsSubstring("Fuente: sistema en Monitor de parlantes"));
}

TEST_CASE("Sin micrófono, sigue grabando con silencio en su lugar y lo retoma cuando vuelve") {
    const AlSalirSeReponen al_salir;
    Banco b("sin-microfono");
    const fs::path dicho = "/tmp/sin-microfono.txt";
    const pid_t hijo = lanzar(b.grabar(), dicho);
    const double arranque = esperar_el_arranque(b);
    esperar(1.0);
    pactl("unload-module " + modulo_de("source_name=microfono"));
    esperar(2.0);
    reponer();
    esperar(1.5);
    const double corte = reloj() - arranque;
    terminar(hijo);
    const json j = b.informe();
    INFO(j.dump(2) << contenido(dicho));
    const json* falta = interrupcion(j, "mic");
    REQUIRE(falta != nullptr);
    std::printf("sin micrófono: %s\n", falta->dump().c_str());
    CHECK(falta->at("motivo") == "sin_dispositivo");
    CHECK(falta->at("hasta_s").get<double>() > falta->at("a_los_s").get<double>() + 1.5);
    CHECK_THAT(falta->at("dispositivo").get<std::string>(), ContainsSubstring("microfono"));
    const double relleno = j.at("fuentes").at("mic").at("relleno_s").get<double>();
    CHECK(relleno > 1.5);
    CHECK(relleno < 3.5);
    CHECK(j.at("pruebas").at(1).at("ok") == false);  // faltó audio, y se dice
    CHECK(j.at("pruebas").at(2).at("ok") == true);   // pero las dos pistas siguen juntas
    const double largo = static_cast<double>(taqui::audio::verificar_wav(b.buscar(".wav"))) / 16000.0;
    CHECK(std::abs(largo - corte) < 0.4);
    CHECK_THAT(contenido(dicho), ContainsSubstring("Fuente: mic sin dispositivo"));
    CHECK_THAT(contenido(dicho), ContainsSubstring("Fuente: mic en microfono"));
}

TEST_CASE("Si desaparecen todas las salidas, no se cuelga y la grabación termina bien") {
    const AlSalirSeReponen al_salir;
    Banco b("sin-salidas");
    const pid_t hijo = lanzar(b.grabar());
    const double arranque = esperar_el_arranque(b);
    esperar(1.0);
    for (const char* marca : {"sink_name=auriculares", "sink_name=parlantes", "source_name=microfono", "sink_name=micro"})
        pactl("unload-module " + modulo_de(marca));
    esperar(2.0);
    const double corte = reloj() - arranque;
    terminar(hijo);
    const json j = b.informe();
    INFO(j.dump(2));
    CHECK(j.at("estado") == "completa");
    REQUIRE(interrupcion(j, "sistema") != nullptr);
    REQUIRE(interrupcion(j, "mic") != nullptr);
    const double largo = static_cast<double>(taqui::audio::verificar_wav(b.buscar(".wav"))) / 16000.0;
    CHECK(std::abs(largo - corte) < 0.5);
}

TEST_CASE("Si el servidor de sonido no responde a quien maneja los dispositivos, se sigue grabando y se puede terminar") {
    Banco b("trabado");
    std::mutex m;
    std::condition_variable cv;
    bool soltar = false;
    std::atomic<bool> trabado{false};
    taqui::audio::PedidoDeCaptura pedido;
    pedido.carpeta = b.carpeta;
    pedido.programa = "taqui";
    pedido.hora = [](const char* formato) { return std::string(formato[2] == '_' ? "grabacion" : "2026-12-05T10:00:00"); };
    // Hace de llamada que no vuelve: el hilo de los dispositivos queda ahí hasta que la prueba lo suelte.
    pedido.al_vigilar = [&] {
        trabado = true;
        std::unique_lock<std::mutex> guardia(m);
        cv.wait(guardia, [&] { return soltar; });
    };
    const double empieza = reloj();
    pedido.cortar = [&] { return reloj() - empieza > 3.0; };
    const auto hecho = taqui::audio::capturar(pedido);
    const double tardo = reloj() - empieza;
    std::printf("trabado: terminar llevó %.1f s en total\n", tardo);
    CHECK(trabado.load());
    CHECK(tardo < 8.0);
    CHECK(hecho.informe.at("estado") == "completa");
    const double largo = static_cast<double>(taqui::audio::verificar_wav(hecho.wav)) / 16000.0;
    CHECK(largo > 2.0);
    CHECK(largo < 3.0);
    {
        const std::lock_guard<std::mutex> guardia(m);
        soltar = true;
    }
    cv.notify_all();
    esperar(0.5);  // que el hilo abandonado salga antes de que se vaya lo que mira
}

TEST_CASE("Los dispositivos también se listan en JSON, con el predeterminado marcado") {
    Banco b("lista-json");
    std::ostringstream salida, errores;
    REQUIRE(taqui::flujo::correr_etapa({"dispositivos", "--json"}, salida, errores) == 0);
    const json lista = json::parse(salida.str(), nullptr, false);
    REQUIRE(lista.is_array());
    const auto buscar = [&](const std::string& id) -> const json* {
        for (const auto& d : lista)
            if (d.at("id") == id) return &d;
        return nullptr;
    };
    const json* micro = buscar("microfono");
    REQUIRE(micro != nullptr);
    CHECK(micro->at("entrada") == true);
    CHECK(micro->at("predeterminado") == true);
    CHECK(micro->at("nombre").is_string());
    const json* salida_nula = buscar("auriculares");
    REQUIRE(salida_nula != nullptr);
    CHECK(salida_nula->at("entrada") == false);
    CHECK(salida_nula->at("predeterminado") == true);
    REQUIRE(buscar("auriculares.monitor") != nullptr);
    CHECK(buscar("auriculares.monitor")->at("entrada") == true);
}

TEST_CASE("La previa cuenta los niveles de lo elegido sin grabar nada") {
    Banco b("previa");
    Sonando suena("parlantes");
    esperar(0.5);
    std::ostringstream salida, errores;
    REQUIRE(taqui::flujo::correr_etapa({"previa", "--mic", "microfono", "--sistema", "parlantes.monitor", "--duracion", "2"},
                                       salida, errores) == 0);
    INFO(salida.str() << errores.str());
    int tramos = 0;
    double mejor_sistema = -120, mejor_mic = -120;
    bool vio_mic = false, vio_sistema = false;
    std::istringstream lineas(salida.str());
    for (std::string linea; std::getline(lineas, linea);) {
        if (const auto fuente = taqui::flujo::entender_fuente(linea)) {
            (fuente->fuente == 0 ? vio_mic : vio_sistema) = true;
            continue;
        }
        const auto niveles = taqui::flujo::entender_niveles(linea);
        if (!niveles) continue;
        ++tramos;
        mejor_mic = std::max(mejor_mic, niveles->entrada_pico_dbfs[0]);
        mejor_sistema = std::max(mejor_sistema, niveles->entrada_pico_dbfs[1]);
    }
    CHECK(vio_mic);
    CHECK(vio_sistema);
    CHECK(tramos >= 10);        // unas diez medidas por segundo
    CHECK(tramos <= 30);
    CHECK(mejor_sistema > -20);  // el tono suena por esa salida
    CHECK(mejor_sistema < 0);
    CHECK(mejor_mic < -60);      // el micrófono de prueba no oye nada
    CHECK(b.buscar(".wav").empty());
    CHECK(b.buscar(".json").empty());
}

TEST_CASE("La previa sin dispositivos elegidos sigue a los predeterminados, y pide los dos o ninguno") {
    Banco b("previa-auto");
    std::ostringstream salida, errores;
    REQUIRE(taqui::flujo::correr_etapa({"previa", "--duracion", "1"}, salida, errores) == 0);
    CHECK_THAT(salida.str(), ContainsSubstring("Nivel:"));
    CHECK(taqui::flujo::correr_etapa({"previa", "--mic", "microfono"}, salida, errores) == 2);
    std::ostringstream otra;
    CHECK(taqui::flujo::correr_etapa({"previa", "--mic", "microfono", "--sistema", "no-esta.monitor", "--duracion", "1"},
                                     otra, errores) == 1);
    CHECK_THAT(errores.str(), ContainsSubstring("no-esta.monitor"));
}
