#include <iostream>
#include <string>
#include <vector>

#include "nucleo/asociacion.h"
#include "oraculo/oraculo.h"

int main(int argc, char** argv) {
    const auto generar = [](const auto& asr, const auto& diarizacion, double duracion_s) {
        return taqui::nucleo::asociar(asr, diarizacion, duracion_s).transcripcion;
    };
    return taqui::oraculo::ejecutar(std::vector<std::string>(argv + 1, argv + argc), generar, std::cout);
}
