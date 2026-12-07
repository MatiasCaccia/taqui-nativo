// Solo las etapas de `taqui`, para que las pruebas de captura puedan cortar una grabación en otro proceso.
#include <iostream>
#include <string>
#include <vector>

#include "flujo/etapas.h"

int main(int argc, char** argv) {
    return taqui::flujo::correr_etapa(std::vector<std::string>(argv + 1, argv + argc), std::cout, std::cerr);
}
