// El posproceso de openai-whisper 20250625 (whisper/timing.py, MIT, © OpenAI), alimentado con las marcas DTW de
// whisper.cpp, seguido de `build_asr` de src/stt/contrato.py. La receta es la que se midió en el ticket 05.
// Licencia: ../../licencias/openai-whisper.txt
#include "motores/palabras.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

#include "nucleo/texto.h"
#include "nucleo/tiempos.h"

namespace taqui::motores {
namespace {

using nlohmann::ordered_json;

constexpr std::int64_t ms_por_marca = 20;
constexpr double minimo_s = 0.02;
constexpr std::string_view puntuacion = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";  // `string.punctuation`
constexpr std::string_view antepuestos = "\"'“¿([{-";
constexpr std::string_view pospuestos = "\"'.。,，!！?？:：”)]}、";
constexpr std::string_view fines_de_oracion = ".。!！?？";

struct Palabra {
    std::string texto;
    std::size_t tokens;
    double ini, fin;
};

struct Segmento {
    std::int64_t ventana_ms;
    double ini, fin;
    std::string texto;
    std::vector<const Token*> tokens;  ///< solo los de texto
    std::vector<Palabra> palabras;     ///< ya con la marca absoluta
};

/// `str.strip`. Un token puede traer un carácter a medias: en ese caso se devuelve igual que vino.
std::string sin_bordes(const std::string& texto) {
    std::u32string caracteres = nucleo::a_caracteres(texto);
    if (nucleo::a_utf8(caracteres) != texto) return texto;
    std::u32string_view v = caracteres;
    while (!v.empty() && nucleo::es_espacio(v.front())) v.remove_prefix(1);
    while (!v.empty() && nucleo::es_espacio(v.back())) v.remove_suffix(1);
    return nucleo::a_utf8(v);
}

/// El `a in b` de Python entre textos: el vacío está en cualquiera.
bool dentro_de(std::string_view a, std::string_view b) { return b.find(a) != std::string_view::npos; }

/// Agrega las palabras de un segmento. Empieza palabra el primer token, uno con espacio adelante o uno de puntuación.
void agrupar(const std::vector<const Token*>& tokens, const std::vector<double>& inicios,
             const std::vector<double>& fines, std::size_t desde, std::vector<Palabra>& palabras) {
    for (std::size_t k = 0; k < tokens.size(); ++k) {
        const std::string& texto = tokens[k]->texto;
        const std::size_t i = desde + k;  // su lugar en la ventana
        if (k == 0 || texto.starts_with(' ') || dentro_de(sin_bordes(texto), puntuacion))
            palabras.push_back({"", 0, inicios[i], fines[i]});
        palabras.back().texto += texto;
        palabras.back().tokens += 1;
        palabras.back().fin = fines[i];
    }
}

/// La mediana de las duraciones que no son cero, hasta 0,7 s; nada si todas son cero.
std::optional<double> mediana(const std::vector<Palabra>& palabras) {
    std::vector<double> duraciones;
    for (const auto& p : palabras)
        if (p.fin - p.ini != 0) duraciones.push_back(p.fin - p.ini);
    if (duraciones.empty()) return std::nullopt;
    std::sort(duraciones.begin(), duraciones.end());
    const std::size_t n = duraciones.size();
    const double medio = n % 2 ? duraciones[n / 2] : (duraciones[n / 2 - 1] + duraciones[n / 2]) / 2;
    return std::min(0.7, medio);
}

void acortar_en_fines_de_oracion(std::vector<Palabra>& palabras, double maximo) {
    for (std::size_t i = 1; i < palabras.size(); ++i) {
        Palabra& p = palabras[i];
        if (p.fin - p.ini <= maximo) continue;
        if (dentro_de(p.texto, fines_de_oracion))
            p.fin = p.ini + maximo;
        else if (dentro_de(palabras[i - 1].texto, fines_de_oracion))
            p.ini = p.fin - maximo;
    }
}

void pegar_puntuacion(std::vector<Palabra>& palabras) {
    if (palabras.size() < 2) return;
    for (std::size_t j = palabras.size() - 1, i = j; i-- > 0;) {
        Palabra& anterior = palabras[i];
        if (anterior.texto.starts_with(' ') && dentro_de(sin_bordes(anterior.texto), antepuestos)) {
            Palabra& siguiente = palabras[j];
            siguiente.texto = anterior.texto + siguiente.texto;
            siguiente.tokens += anterior.tokens;
            anterior.texto.clear();
            anterior.tokens = 0;
        } else {
            j = i;
        }
    }
    for (std::size_t i = 0, j = 1; j < palabras.size(); ++j) {
        Palabra& anterior = palabras[i];
        Palabra& siguiente = palabras[j];
        if (!anterior.texto.ends_with(' ') && dentro_de(siguiente.texto, pospuestos)) {
            anterior.texto += siguiente.texto;
            anterior.tokens += siguiente.tokens;
            siguiente.texto.clear();
            siguiente.tokens = 0;
        } else {
            i = j;
        }
    }
}

/// Reparte las palabras de una ventana entre sus segmentos y ajusta los bordes, como `add_word_timestamps`.
void marcar_ventana(std::vector<Segmento>::iterator desde, std::vector<Segmento>::iterator hasta, double& ultimo) {
    std::vector<const Token*> tokens;
    for (auto s = desde; s != hasta; ++s) tokens.insert(tokens.end(), s->tokens.begin(), s->tokens.end());
    const double ventana_s = static_cast<double>(desde->ventana_ms) / 1000;
    std::vector<double> inicios, fines;
    for (const Token* t : tokens) {
        if (t->t_dtw < 0)
            throw ErrorMotor("ejecucion", "Faltan las marcas DTW: las marcas por palabra no quedaron activas.");
        inicios.push_back(fines.empty() ? 0.0 : fines.back());
        fines.push_back(static_cast<double>(t->t_dtw) / 100 - ventana_s);
    }
    std::vector<Palabra> palabras;
    std::size_t primero = 0;
    for (auto s = desde; s != hasta; primero += s->tokens.size(), ++s) agrupar(s->tokens, inicios, fines, primero, palabras);
    const std::optional<double> medida = mediana(palabras);
    const double media = medida.value_or(0.0), maximo = media * 2;
    if (medida) acortar_en_fines_de_oracion(palabras, maximo);
    pegar_puntuacion(palabras);

    std::size_t siguiente = 0;
    for (auto s = desde; s != hasta; ++s) {
        for (std::size_t usados = 0; siguiente < palabras.size() && usados < s->tokens.size(); ++siguiente) {
            const Palabra& p = palabras[siguiente];
            if (!p.texto.empty())
                s->palabras.push_back({p.texto, p.tokens, nucleo::redondear_a(ventana_s + p.ini, 2),
                                       nucleo::redondear_a(ventana_s + p.fin, 2)});
            usados += p.tokens;
        }
        if (s->palabras.empty()) continue;
        auto& w = s->palabras;
        // Las dos primeras palabras después de una pausa no pueden ser demasiado largas.
        if (w[0].fin - ultimo > media * 4 &&
            (w[0].fin - w[0].ini > maximo || (w.size() > 1 && w[1].fin - w[0].ini > maximo * 2))) {
            if (w.size() > 1 && w[1].fin - w[1].ini > maximo)
                w[0].fin = w[1].ini = std::max(w[1].fin / 2, w[1].fin - maximo);
            w[0].ini = std::max(0.0, w[0].fin - maximo);
        }
        // Si la primera o la última son muy largas, vale la marca del segmento.
        if (s->ini < w[0].fin && s->ini - 0.5 > w[0].ini)
            w[0].ini = std::max(0.0, std::min(w[0].fin - media, s->ini));
        else
            s->ini = w[0].ini;
        if (s->fin > w.back().ini && s->fin + 0.5 < w.back().fin)
            w.back().fin = std::max(w.back().ini + media, s->fin);
        else
            s->fin = w.back().fin;
        ultimo = s->fin;
    }
}

/// Decisión del 3 de diciembre (ticket 05): sin esto, una palabra sin duración deja a su segmento sin marcas.
void dar_duracion_minima(Segmento& s) {
    for (auto& p : s.palabras) {
        if (std::llround(p.fin * 1000) - std::llround(p.ini * 1000) >= std::llround(minimo_s * 1000)) continue;
        const double fin = std::min(p.ini + minimo_s, s.fin);
        p.ini = std::max(fin - minimo_s, 0.0);
        p.fin = fin;
    }
}

bool es_tiempo(double t) { return std::isfinite(t) && t >= 0; }

/// Como `build_asr`: sin segmentos ni palabras vacíos, y con los tiempos en milisegundos.
ordered_json escribir_segmento(const Segmento& s) {
    auto palabras = ordered_json::array();
    for (const auto& p : s.palabras) {
        const std::string texto = sin_bordes(p.texto);
        if (texto.empty() || !es_tiempo(p.ini) || !es_tiempo(p.fin) || p.ini >= p.fin) continue;
        const auto i = nucleo::cuantizar(p.ini, p.fin);
        palabras.push_back({{"word", texto}, {"start", nucleo::segundos(i.ini)}, {"end", nucleo::segundos(i.fin)}});
    }
    ordered_json inicio = nullptr, fin = nullptr;
    if (es_tiempo(s.ini) && es_tiempo(s.fin) && s.ini < s.fin) {
        const auto i = nucleo::cuantizar(s.ini, s.fin);
        inicio = nucleo::segundos(i.ini);
        fin = nucleo::segundos(i.fin);
    }
    return {{"start", inicio}, {"end", fin}, {"text", sin_bordes(s.texto)}, {"words", std::move(palabras)}};
}

}  // namespace

ordered_json armar_asr(const std::vector<SegmentoCrudo>& crudos, Vocabulario vocabulario) {
    std::vector<Segmento> segmentos;
    for (const auto& crudo : crudos) {
        Segmento s{0, static_cast<double>(crudo.inicio_ms) / 1000, static_cast<double>(crudo.fin_ms) / 1000, crudo.texto, {}, {}};
        int cierre = -1;
        for (const auto& token : crudo.tokens) {
            if (token.id < vocabulario.fin_de_texto) s.tokens.push_back(&token);
            if (token.id >= vocabulario.primera_marca) cierre = token.id;
        }
        if (s.tokens.empty()) {
            if (!sin_bordes(crudo.texto).empty())
                throw ErrorMotor("ejecucion", "Un segmento tiene texto pero no tokens.");
            continue;
        }
        if (cierre <= vocabulario.primera_marca)
            throw ErrorMotor("ejecucion", "Un segmento no trae la marca de tiempo que lo cierra.");
        // La ventana de decodificación se recupera de esa marca.
        s.ventana_ms = crudo.fin_ms - ms_por_marca * (cierre - vocabulario.primera_marca);
        segmentos.push_back(std::move(s));
    }
    double ultimo = 0.0;
    for (auto desde = segmentos.begin(); desde != segmentos.end();) {
        auto hasta = std::find_if(desde, segmentos.end(),
                                  [&](const Segmento& s) { return s.ventana_ms != desde->ventana_ms; });
        marcar_ventana(desde, hasta, ultimo);
        ultimo = std::prev(hasta)->fin;
        desde = hasta;
    }
    auto salida = ordered_json::array();
    for (auto& s : segmentos) {
        dar_duracion_minima(s);
        if (sin_bordes(s.texto).empty()) {
            for (const auto& p : s.palabras)
                if (!sin_bordes(p.texto).empty()) throw ErrorMotor("contrato", "Un segmento sin texto tiene palabras.");
            continue;
        }
        salida.push_back(escribir_segmento(s));
    }
    return {{"language", "es"}, {"segments", std::move(salida)}};
}

}  // namespace taqui::motores
