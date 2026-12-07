#include "audio/medicion.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "audio/wav.h"

namespace taqui::audio {
namespace {

using nlohmann::json;

constexpr double dos_pi = 6.283185307179586476925;

double redondeado(double valor, int decimales) {
    const double escala = std::pow(10.0, decimales);
    return std::round(valor * escala) / escala;
}

/// En dBFS con un decimal; sin señal no hay número.
json dbfs(double lineal) { return lineal > 0 ? json(redondeado(20 * std::log10(lineal), 1)) : json(nullptr); }

double faltante(const FuenteMedida& f) { return redondeado(f.reloj_s - static_cast<double>(f.cuadros) / f.hz, 3); }

/// Cuánto se corrió respecto del reloj, descontado el silencio que ocupó el lugar de lo que faltó.
double corrida(const FuenteMedida& f) {
    return redondeado(f.reloj_s - static_cast<double>(f.cuadros + f.rellenos) / f.hz, 3);
}

json prueba(const char* nombre, bool bien, json detalle) {
    return {{"prueba", nombre}, {"ok", bien}, {"detalle", std::move(detalle)}};
}

json o_nada(const std::optional<double>& valor) { return valor ? json(*valor) : json(nullptr); }

}  // namespace

std::optional<double> inicio_del_tono(const std::vector<float>& muestras, double hasta_s) {
    constexpr std::size_t trama = frecuencia_hz / 100, seguidas = 10;
    const std::size_t largo = std::min(muestras.size(), static_cast<std::size_t>(std::max(0.0, hasta_s) * frecuencia_hz));
    std::size_t van = 0;
    for (std::size_t i = 0; i + trama <= largo; i += trama) {
        double total = 0, seno = 0, coseno = 0;
        for (std::size_t j = 0; j < trama; ++j) {
            const double x = muestras[i + j], fase = dos_pi * tono_hz * static_cast<double>(j) / frecuencia_hz;
            total += x * x;
            seno += x * std::sin(fase);
            coseno += x * std::cos(fase);
        }
        total /= trama;
        // La energía que explica una senoide de 1 kHz ajustada a la trama.
        const double banda = 2 * (seno * seno + coseno * coseno) / (static_cast<double>(trama) * trama);
        van = banda > 1e-6 && banda / (total + 1e-12) > 0.5 ? van + 1 : 0;
        if (van == seguidas) return redondeado(static_cast<double>(i - (seguidas - 1) * trama) / frecuencia_hz, 3);
    }
    return std::nullopt;
}

double continuidad_del_tono(const std::vector<float>& muestras, std::uint32_t hz, double inicio_s) {
    const auto desde = static_cast<std::size_t>(std::max(0.0, (inicio_s + 0.1) * hz));
    if (desde >= muestras.size()) return 0.0;
    const std::size_t cuantas = std::min(muestras.size() - desde, static_cast<std::size_t>((tono_s - 0.2) * hz));
    std::size_t con_senal = 0;
    for (std::size_t i = desde; i < desde + cuantas; ++i) con_senal += std::fabs(muestras[i]) > 1e-4F ? 1U : 0U;
    return cuantas == 0 ? 0.0 : redondeado(static_cast<double>(con_senal) / static_cast<double>(cuantas), 3);
}

json informe_de_fuente(const FuenteMedida& f) {
    return {{"dispositivo", f.dispositivo},
            {"fs_original_hz", f.hz},
            {"muestras", f.cuadros},
            {"duracion_muestras_s", redondeado(static_cast<double>(f.cuadros) / f.hz, 3)},
            {"duracion_reloj_s", redondeado(f.reloj_s, 3)},
            {"faltante_s", faltante(f)},
            {"relleno_s", redondeado(static_cast<double>(f.rellenos) / f.hz, 3)},
            {"overflows", f.desbordes},
            {"desfase_inicio_s", redondeado(f.desfase_s, 4)},
            {"rms_dbfs", dbfs(f.rms)},
            {"pico_dbfs", dbfs(f.pico)}};
}

json pruebas_de_captura(const std::vector<FuenteMedida>& fuentes, double duracion_s, double umbral_dbfs,
                        std::uint64_t muestras, std::uint64_t saturadas, const std::optional<TonoMedido>& tono) {
    const double tolerancia = 0.05 + 0.001 * duracion_s;
    bool con_senal = true, completas = true;
    json niveles = json::object(), perdidas = json::object(), desfases = json::object();
    double menor = 0, mayor = 0;
    for (std::size_t i = 0; i < fuentes.size(); ++i) {
        const FuenteMedida& f = fuentes[i];
        const json rms = dbfs(f.rms);
        con_senal = con_senal && rms.is_number() && rms.get<double>() > umbral_dbfs;
        completas = completas && f.desbordes == 0 && std::fabs(faltante(f)) <= tolerancia;
        niveles[f.nombre] = rms;
        perdidas[f.nombre] = {{"overflows", f.desbordes}, {"faltante_s", faltante(f)}};
        desfases[f.nombre] = redondeado(f.desfase_s, 4);
        menor = i == 0 ? corrida(f) : std::min(menor, corrida(f));
        mayor = i == 0 ? corrida(f) : std::max(mayor, corrida(f));
    }
    niveles["umbral_dbfs"] = umbral_dbfs;
    perdidas["tolerancia_s"] = redondeado(tolerancia, 3);
    json pruebas = json::array(
        {prueba("ambas fuentes registran señal", con_senal, niveles),
         prueba("sin pérdidas", completas, perdidas),
         prueba("sin desincronización", mayor - menor <= tolerancia,
                {{"desfase_inicio_compensado_s", desfases}, {"deriva_s", redondeado(mayor - menor, 3)}}),
         prueba("salida procesable (mono, 16 kHz, PCM 16)", muestras > 0,
                {{"fs_hz", frecuencia_hz},
                 {"canales", 1},
                 {"formato", "PCM_16"},
                 {"duracion_s", redondeado(static_cast<double>(muestras) / frecuencia_hz, 3)},
                 {"muestras_saturadas", saturadas}})});
    if (tono) {
        const bool a_tiempo = tono->en_sistema_s && *tono->en_sistema_s - tono->enviado_s >= -0.1 &&
                              *tono->en_sistema_s - tono->enviado_s <= 0.5;
        json retardo = nullptr;
        if (tono->en_sistema_s && tono->en_mic_s) retardo = redondeado(*tono->en_mic_s - *tono->en_sistema_s, 3);
        pruebas.push_back(prueba("tono de prueba capturado como audio del sistema", a_tiempo && tono->continuidad >= 0.98,
                                 {{"enviado_s", redondeado(tono->enviado_s, 3)},
                                  {"detectado_sistema_s", o_nada(tono->en_sistema_s)},
                                  {"continuidad", tono->continuidad},
                                  {"detectado_mic_s", o_nada(tono->en_mic_s)},
                                  {"retardo_mic_vs_sistema_s", retardo}}));
    }
    return pruebas;
}

}  // namespace taqui::audio
