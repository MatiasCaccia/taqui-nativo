// Un `taqui --etapa procesar` de mentira para probar la ventana. Qué pasa lo decide el nombre del primer audio:
// «bien» termina, «falla» se rompe al transcribir, «lento» espera hasta que le pidan terminar y «voces» deja una
// reunión completa, con audio y dos voces para nombrar.
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "audio/wav.h"
#include "flujo/etapas.h"
#include "flujo/grabacion.h"
#include "motores/instalacion.h"
#include "reunion_con_voces.h"

#ifndef _WIN32
#include <poll.h>
#include <unistd.h>
#endif

namespace {

namespace fs = std::filesystem;
volatile std::sig_atomic_t cortar = 0;

void escribir(const fs::path& ruta, const std::string& contenido) { std::ofstream(ruta, std::ios::binary) << contenido; }

void estado(const fs::path& reunion, const std::string& como, const std::string& etapa, const std::string& error = "") {
    escribir(reunion / "workflow.json", R"({"version":2,"estado":")" + como + R"(","etapa":")" + etapa +
                                            R"(","error":)" + (error.empty() ? "null" : "\"" + error + "\"") +
                                            R"(,"etapas":{}})");
}

void decir(const std::string& linea) { std::cout << linea << std::endl; }

/// Copia a un archivo los cambios del mezclador que hayan llegado.
void anotar_ordenes(const fs::path& donde) {
#ifndef _WIN32
    pollfd entrada{0, POLLIN, 0};
    while (poll(&entrada, 1, 0) > 0) {
        char tanda[256];
        const auto n = read(0, tanda, sizeof tanda);
        if (n <= 0) return;
        std::ofstream(donde, std::ios::binary | std::ios::app) << std::string(tanda, static_cast<std::size_t>(n));
    }
#else
    // Sin mirar la entrada sin esperar: la lee el hilo que vigila el cierre.
    const std::string llegado = taqui::flujo::leido_de_la_entrada();
    if (!llegado.empty()) std::ofstream(donde, std::ios::binary | std::ios::app) << llegado;
#endif
}

/// `--etapa grabar`: cuenta niveles hasta que le pidan terminar y deja la reunión sin procesar. Con un archivo
/// `sin-sonido` en la carpeta de las reuniones, no graba.
int grabar(const std::vector<std::string>& a) {
    fs::path salida, reunion;
    std::string pedido;
    for (std::size_t i = 0; i < a.size(); ++i) {
        pedido += a[i] + "\n";
        if (a[i] == "--salida" && i + 1 < a.size()) salida = a[i + 1];
        if (a[i] == "--reunion" && i + 1 < a.size()) reunion = a[i + 1];
    }
    if (fs::exists(salida.parent_path() / "sin-sonido")) {
        std::cerr << "No hay un servidor de sonido PulseAudio o PipeWire.\n";
        return 1;
    }
    if (fs::exists(salida.parent_path() / "se-rompe")) {
        // Se corta con audio ya escrito: queda para recuperar.
        fs::create_directories(salida);
        { taqui::audio::EscritorWav(salida / "cortada.wav").escribir(std::vector<float>(32000, 0.1F)); }
        escribir(salida / "cortada.json", R"({"archivo":"cortada.wav","inicio":"2026-12-05T10:00:00","estado":"grabando"})");
        std::cerr << "Se rompió el disco.\n";
        return 1;
    }
    decir(taqui::flujo::linea_de_fuente(0, "Micrófono interno"));
    decir(taqui::flujo::linea_de_fuente(1, "Monitor de auriculares"));
    if (fs::exists(salida.parent_path() / "sin-micro")) decir(taqui::flujo::linea_de_fuente(0, ""));
    taqui::audio::Niveles niveles;
    niveles.rms[0] = niveles.entrada_rms[0] = 0.1;
    niveles.pico[0] = niveles.entrada_pico[0] = fs::exists(salida.parent_path() / "clip") ? 1.0 : 0.3;
    niveles.saturadas = fs::exists(salida.parent_path() / "satura") ? 3 : 0;
    decir("Grabando en " + salida.string() + ".");
    for (int i = 0; i < 600 && !cortar; ++i) {
        niveles.segundos = 0.5 * i;
        decir(taqui::flujo::linea_de_niveles(niveles));
        anotar_ordenes(salida.parent_path() / "ordenes.txt");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // guardar lleva un rato
    escribir(reunion / "pedido.txt", pedido);
    escribir(reunion / "ingesta.json", R"({"duracion_s":3,"fuentes":[{"nombre_original":"grabada.wav"}]})");
    escribir(reunion / "captura.json", R"({"pruebas":[{"prueba":"ambas fuentes registran señal","ok":false}]})");
    estado(reunion, "pendiente", "");
    return 0;
}

/// `--etapa dispositivos --json`: los de siempre, con un micrófono y una salida de más.
int dispositivos() {
    decir(R"([{"id":"auriculares","nombre":"Auriculares","entrada":false,"predeterminado":true},)"
          R"({"id":"auriculares.monitor","nombre":"Monitor de Auriculares","entrada":true,"predeterminado":false},)"
          R"({"id":"hdmi","nombre":"Monitor HDMI","entrada":false,"predeterminado":false},)"
          R"({"id":"hdmi.monitor","nombre":"Monitor de Monitor HDMI","entrada":true,"predeterminado":false},)"
          R"({"id":"interno","nombre":"Micrófono interno","entrada":true,"predeterminado":true},)"
          R"({"id":"usb","nombre":"Micrófono USB","entrada":true,"predeterminado":false}])");
    return 0;
}

/// `--etapa previa`: cuenta niveles hasta que le pidan terminar. Anota cómo la pidieron en el archivo de
/// TAQUI_FALSO_PREVIA, una línea por vez, para saber cuántas veces y con qué se la lanzó. Con «usb» como micrófono,
/// el nivel es más alto; con «no-esta» falla como la de verdad.
int previa(const std::vector<std::string>& a) {
    std::string pedido, mic = "interno", sistema = "auriculares.monitor";
    for (std::size_t i = 0; i < a.size(); ++i) {
        pedido += a[i] + " ";
        if (a[i] == "--mic" && i + 1 < a.size()) mic = a[i + 1];
        if (a[i] == "--sistema" && i + 1 < a.size()) sistema = a[i + 1];
    }
    const std::string donde = taqui::motores::variable("TAQUI_FALSO_PREVIA");
    if (!donde.empty()) std::ofstream(donde, std::ios::app) << pedido << "\n";
    if (mic == "no-esta") {
        std::cerr << "No existe la entrada de audio «no-esta».\n";
        return 1;
    }
    decir(taqui::flujo::linea_de_fuente(0, mic == "usb" ? "Micrófono USB" : "Micrófono interno"));
    decir(taqui::flujo::linea_de_fuente(1, "Monitor de " + sistema));
    taqui::audio::Niveles niveles;
    niveles.rms[0] = niveles.entrada_rms[0] = mic == "usb" ? 0.2 : 0.1;
    niveles.pico[0] = niveles.entrada_pico[0] = mic == "usb" ? 0.9 : 0.3;
    for (int i = 0; i < 600 && !cortar; ++i) {
        niveles.segundos = 0.1 * i;
        decir(taqui::flujo::linea_de_niveles(niveles));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGTERM, [](int) { cortar = 1; });
#ifdef _WIN32
    // Windows no tiene señal de terminar: la ventana cierra la entrada (igual que con el taqui de verdad).
    if (!taqui::motores::variable("TAQUI_CORTE_POR_ENTRADA").empty()) taqui::flujo::cortar_cuando_se_cierre_la_entrada([] { cortar = 1; });
#endif
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() > 1 && a[0] == "--etapa" && a[1] == "grabar") return grabar(a);
    if (a.size() > 1 && a[0] == "--etapa" && a[1] == "dispositivos") return dispositivos();
    if (a.size() > 1 && a[0] == "--etapa" && a[1] == "previa") return previa(a);
    if (a.size() > 1 && a[0] == "--etapa" && a[1] == "recuperar")  // la de verdad: no necesita motores
        return taqui::flujo::correr_etapa({a.begin() + 1, a.end()}, std::cout, std::cerr);
    if (a.size() < 4 || a[0] != "--etapa" || a[1] != "procesar" || a[2] != "--reunion") return 2;
    const fs::path reunion = a[3];
    fs::create_directories(reunion);
    std::string como;
    std::string pedido;
    for (const auto& parte : a) pedido += parte + "\n";
    escribir(reunion / "pedido.txt", pedido);
    if (a.size() > 4 && a[4] != "--dispositivo") {
        como = fs::path(a[4]).stem().string();
        escribir(reunion / "falso.txt", como);
    } else {
        std::ifstream(reunion / "falso.txt") >> como;
    }
    estado(reunion, "procesando", "preparar");
    decir("Etapa preparar…");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // el nombre se sabe recién al terminar de importar
    escribir(reunion / "ingesta.json", R"({"duracion_s":60,"fuentes":[{"nombre_original":")" + como + R"(.wav"}]})");
    decir("Etapa voces…");
    estado(reunion, "procesando", "transcribir");
    decir("Etapa transcribir…");
    decir("Avance: 50 %");
    if (como == "falla") {
        estado(reunion, "fallido", "transcribir", "se rompió el motor");
        std::cerr << "La etapa transcribir terminó mal (código 1): se rompió el motor\n";
        return 1;
    }
    if (como == "lento") {
        for (int i = 0; i < 600 && !cortar; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        estado(reunion, "cancelado", "transcribir");
        std::cerr << "Cancelado.\n";
        return 1;
    }
    if (como == "voces") {
        crear_reunion_con_voces(reunion);
        escribir(reunion / "ingesta.json", R"({"duracion_s":16,"fuentes":[]})");
        decir("Etapa asociar…");
        decir("Listo.");
        return 0;
    }
    fs::copy_file(TAQUI_TRANSCRIPCION, reunion / "transcription.json", fs::copy_options::overwrite_existing);
    estado(reunion, "completado", "asociar");
    decir("Etapa asociar…");
    decir("Listo.");
    return 0;
}
