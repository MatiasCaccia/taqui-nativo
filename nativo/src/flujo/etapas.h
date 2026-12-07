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
/// avisa (desde otro hilo, una sola vez) cuando eso pasa. Lo que llegue por la entrada hasta entonces se descarta.
void cortar_cuando_se_cierre_la_entrada(std::function<void()> alcerrar);

}  // namespace taqui::flujo
