// Para encontrar por qué se cae la ventana en Windows: con TAQUI_AVISO_DE_CAIDA en el entorno, una caída escribe en la
// salida de errores el código, el módulo y la pila con los nombres de las funciones (si el .pdb está junto al programa).
#pragma once

namespace taqui::app {

/// No hace nada fuera de Windows ni si la variable no está puesta.
void instalar_aviso_de_caida();

}  // namespace taqui::app
