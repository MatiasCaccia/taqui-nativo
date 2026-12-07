#include "motores/proceso.h"

#include <cerrno>
#include <cstdint>
#include <memory>
#include <tuple>

#include <reproc/reproc.h>

#include "audio/rutas.h"

namespace taqui::motores {

Corrida correr_programa(const std::vector<std::string>& argumentos, const std::function<bool()>& cancelar,
                        const std::function<void(std::string_view)>& al_leer, const std::vector<std::string>& variables) {
    std::vector<const char*> argv;
    for (const auto& a : argumentos) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    std::vector<const char*> entorno;
    for (const auto& v : variables) entorno.push_back(v.c_str());
    entorno.push_back(nullptr);
    const std::string programa = audio::en_utf8(audio::desde_utf8(argumentos.at(0)).filename());
    const std::unique_ptr<reproc_t, reproc_t* (*)(reproc_t*)> proceso(reproc_new(), reproc_destroy);
    reproc_options opciones{};
    opciones.redirect.in.type = REPROC_REDIRECT_DISCARD;
    opciones.redirect.out.type = REPROC_REDIRECT_PIPE;
    opciones.redirect.err.type = REPROC_REDIRECT_PIPE;
    // Si algo sale mal acá adentro, que no quede corriendo.
    opciones.stop = {{REPROC_STOP_TERMINATE, 2000}, {REPROC_STOP_KILL, 5000}, {REPROC_STOP_NOOP, 0}};
    opciones.env.extra = entorno.data();
    const int arranque = reproc_start(proceso.get(), argv.data(), opciones);
    if (arranque < 0) throw ErrorMotor("ejecucion", "No se pudo ejecutar " + programa + ": " + reproc_strerror(arranque));

    const auto cortar_si_se_pidio = [&] {
        if (!cancelar || !cancelar()) return;
        reproc_stop(proceso.get(), opciones.stop);
        throw Cancelado();
    };
    Corrida corrida;
    for (;;) {
        cortar_si_se_pidio();
        reproc_event_source fuente{proceso.get(), REPROC_EVENT_OUT | REPROC_EVENT_ERR, 0};
        const int hay = reproc_poll(&fuente, 1, 100);
        if (hay == REPROC_EPIPE) break;  // cerró las dos salidas
        if (hay < 0) {
            cortar_si_se_pidio();
            if (hay == -EINTR) continue;
            throw ErrorMotor("ejecucion", "Se perdió el contacto con " + programa + ": " + reproc_strerror(hay));
        }
        if (hay == 0) continue;
        for (const auto& [evento, flujo, destino] :
             {std::tuple{REPROC_EVENT_OUT, REPROC_STREAM_OUT, &corrida.salida},
              std::tuple{REPROC_EVENT_ERR, REPROC_STREAM_ERR, &corrida.errores}}) {
            if (!(fuente.events & evento)) continue;
            std::uint8_t bloque[4096];
            const int leidos = reproc_read(proceso.get(), flujo, bloque, sizeof bloque);
            if (leidos <= 0) continue;
            const std::string_view tanda(reinterpret_cast<const char*>(bloque), static_cast<std::size_t>(leidos));
            destino->append(tanda);
            if (flujo == REPROC_STREAM_OUT && al_leer) al_leer(tanda);
        }
    }
    for (;;) {
        corrida.codigo = reproc_wait(proceso.get(), 100);
        // Con Ctrl+C el otro programa también recibe la señal: si murió porque se pidió cortar, no es una falla suya.
        if (corrida.codigo != 0) cortar_si_se_pidio();
        if (corrida.codigo != REPROC_ETIMEDOUT) return corrida;
    }
}

std::string ultimo_dicho(const std::string& dicho) {
    const auto fin = dicho.find_last_not_of(" \t\r\n");
    if (fin == std::string::npos) return "sin detalle";
    constexpr std::size_t largo = 600;
    std::size_t desde = fin + 1 > largo ? fin + 1 - largo : 0;
    while (desde < fin && (static_cast<unsigned char>(dicho[desde]) & 0xC0) == 0x80) ++desde;
    return dicho.substr(desde, fin + 1 - desde);
}

}  // namespace taqui::motores
