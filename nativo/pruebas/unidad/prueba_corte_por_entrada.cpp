// En Windows no se le puede mandar una señal de terminar a un proceso de consola: quien lo lanza le cierra la entrada y
// el proceso lo toma como pedido de corte. La función es la misma en todos los sistemas; lo que cambia es quién la usa.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "flujo/etapas.h"

#ifndef _WIN32
#include <unistd.h>

TEST_CASE("Al cerrarse la entrada se pide el corte, y no antes", "[corte]") {
    int tubo[2];
    REQUIRE(pipe(tubo) == 0);
    const int entrada_original = dup(0);
    REQUIRE(dup2(tubo[0], 0) == 0);
    close(tubo[0]);

    std::atomic<bool> corte{false};
    taqui::flujo::cortar_cuando_se_cierre_la_entrada([&] { corte = true; });

    REQUIRE(write(tubo[1], "algo\n", 5) == 5);  // que llegue algo no es pedir el corte
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK_FALSE(corte);

    close(tubo[1]);
    for (int i = 0; i < 100 && !corte; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(corte);

    dup2(entrada_original, 0);
    close(entrada_original);
}

// Donde no se puede mirar la entrada sin esperar (Windows), la grabación recibe las órdenes del mezclador por el mismo
// hilo que vigila el cierre: lo que llega queda aparte para quien lo pida.
TEST_CASE("Lo que llega por la entrada queda para leerlo aparte y se lee una sola vez", "[corte]") {
    int tubo[2];
    REQUIRE(pipe(tubo) == 0);
    const int entrada_original = dup(0);
    REQUIRE(dup2(tubo[0], 0) == 0);
    close(tubo[0]);

    taqui::flujo::leido_de_la_entrada();  // lo que dejó la prueba anterior, que usa el mismo estado del proceso
    taqui::flujo::cortar_cuando_se_cierre_la_entrada([] {});
    REQUIRE(write(tubo[1], "volumen mic -3\n", 15) == 15);
    std::string llegado;
    for (int i = 0; i < 100 && llegado.find('\n') == std::string::npos; ++i) {
        llegado += taqui::flujo::leido_de_la_entrada();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(llegado == "volumen mic -3\n");
    CHECK(taqui::flujo::leido_de_la_entrada().empty());

    close(tubo[1]);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    dup2(entrada_original, 0);
    close(entrada_original);
}
#endif
