// Un speakrs de mentira para las pruebas. Anota cómo lo llamaron y hace lo que digan los archivos de la carpeta de
// modelos: `falla-<modo>` (escribe su contenido en stderr y falla), `duerme-<modo>` (no termina) o `hip.rttm`.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
    const std::vector<std::string> argumentos(argv + 1, argv + argc);
    std::string modo, modelos;
    for (std::size_t i = 0; i + 1 < argumentos.size(); ++i) {
        if (argumentos[i] == "--mode") modo = argumentos[i + 1];
        if (argumentos[i] == "--model-dir") modelos = argumentos[i + 1];
    }
    const std::filesystem::path carpeta = modelos;
    std::ofstream llamadas(carpeta / "llamadas.txt", std::ios::app | std::ios::binary);  // LF también en Windows
    for (const auto& a : argumentos) llamadas << a << '\n';
    llamadas.close();
    if (std::filesystem::exists(carpeta / ("duerme-" + modo))) {
        std::ofstream(carpeta / "durmiendo") << "si";
        std::this_thread::sleep_for(std::chrono::seconds(60));
    }
    std::ifstream falla(carpeta / ("falla-" + modo));
    if (falla) {
        std::cerr << falla.rdbuf();
        return 1;
    }
    std::ifstream rttm(carpeta / "hip.rttm");
    std::cout << rttm.rdbuf();
    return 0;
}
