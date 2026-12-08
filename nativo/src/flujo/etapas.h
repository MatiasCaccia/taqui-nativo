#pragma once

#include <functional>
#include <ostream>
#include <string>
#include <vector>

namespace taqui::flujo {

/// `taqui --etapa …`: corre una etapa sin interfaz. `argumentos` (UTF-8) son los que siguen a `--etapa`.
/// Devuelve el código de salida: 0 bien, 1 falló la etapa, 2 argumentos mal puestos.
int correr_etapa(const std::vector<std::string>& argumentos, std::ostream& salida, std::ostream& errores);

/// Windows no puede mandarle a un proceso de consola un pedido de terminar: quien lo lanza le cierra la entrada. Esto
/// avisa (desde otro hilo, una sola vez) cuando eso pasa. Un solo hilo lee la entrada, aunque se lo pida varias veces.
void cortar_cuando_se_cierre_la_entrada(std::function<void()> alcerrar);

/// Lo que llegó por la entrada desde la última vez, para quien lo necesite (las órdenes del mezclador al grabar). Solo
/// llega algo si `cortar_cuando_se_cierre_la_entrada` está leyendo.
std::string leido_de_la_entrada();

}  // namespace taqui::flujo
