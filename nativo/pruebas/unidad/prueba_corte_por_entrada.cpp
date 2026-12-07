// En Windows no se le puede mandar una señal de terminar a un proceso de consola: quien lo lanza le cierra la entrada y
// el proceso lo toma como pedido de corte. La función es la misma en todos los sistemas; lo que cambia es quién la usa.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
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
#endif
