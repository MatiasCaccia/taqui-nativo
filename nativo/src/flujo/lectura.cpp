// La vista de lectura, como en src/interfaz/presentacion.py.
#include "flujo/lectura.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <string_view>
#include <system_error>

#include "flujo/anotaciones.h"
#include "nucleo/contrato.h"
#include "nucleo/texto.h"

namespace taqui::flujo {
namespace {

using nlohmann::json;

constexpr double pausa_maxima_ms = 1000;  // umbral de presentación, no de asociación

const json& campo(const json& objeto, const char* clave) {
    static const json nulo;
    const auto it = objeto.find(clave);
    return it == objeto.end() ? nulo : *it;
}

void comprobar(const json& datos) {
    if (!datos.is_object() || !campo(datos, "segments").is_array())
        throw ErrorLectura("La transcripción no contiene una lista de segmentos.");
    std::set<std::string> etiquetas;
    const auto anotar = [&](const json& item) {
        if (item.is_object() && campo(item, "speaker").is_string()) etiquetas.insert(item["speaker"].get<std::string>());
    };
    for (const auto& fila : datos["segments"]) {
        if (fila.is_object() && !campo(fila, "speaker").is_null() &&
            (!fila["speaker"].is_string() || nucleo::en_blanco(fila["speaker"].get_ref<const std::string&>())))
            throw ErrorLectura("La etiqueta del hablante debe ser texto o nula.");
        anotar(fila);
        if (fila.is_object() && campo(fila, "speakers_detected").is_array())
            for (const auto& detectado : fila["speakers_detected"]) anotar(detectado);
    }
    // Sin la duración del audio a mano: no se controla el límite final.
    const auto violaciones =
        nucleo::violaciones_transcripcion(datos, std::numeric_limits<double>::infinity(), etiquetas);
    if (violaciones.empty()) return;
    std::string todas;
    for (const auto& v : violaciones) todas += (todas.empty() ? "" : "\n") + v;
    throw ErrorLectura(todas);
}

/// Qué filas pisan en el tiempo a una vecina. No es la marca `overlap`, que habla de voces.
std::vector<bool> cruzadas(const json& filas) {
    std::vector<bool> salida;
    double fin_previo = -1.0;
    for (std::size_t i = 0; i < filas.size(); ++i) {
        const json& s = filas[i];
        if (s["start"].is_null()) {
            salida.push_back(true);
            continue;
        }
        const bool pisa_la_siguiente = i + 1 < filas.size() && !filas[i + 1]["start"].is_null() &&
                                       filas[i + 1]["start"].get<double>() < s["end"].get<double>();
        salida.push_back(s["start"].get<double>() < fin_previo || pisa_la_siguiente);
        fin_previo = std::max(fin_previo, s["end"].get<double>());
    }
    return salida;
}

bool va_con_la_anterior(const json& s, const json& a, bool cruzada, bool anterior_cruzada) {
    const json& precision = campo(s, "timing");
    return !s["speaker"].is_null() && s["speaker"] == a["speaker"] && s["name"] == a["name"] && s["ambiguous"] == false &&
           a["ambiguous"] == false && !cruzada && !anterior_cruzada && precision == campo(a, "timing") &&
           (precision.is_null() || precision == "word") && campo(s, "speakers_detected") == campo(a, "speakers_detected") &&
           [&] {
               const double pausa =
                   std::nearbyint(s["start"].get<double>() * 1000) - std::nearbyint(a["end"].get<double>() * 1000);
               return 0 <= pausa && pausa <= pausa_maxima_ms;
           }();
}

std::string marca_tiempo(double segundos) {
    const auto total = static_cast<long long>(std::nearbyint(segundos * 1000));
    char texto[40];
    std::snprintf(texto, sizeof texto, "%02lld:%02lld:%02lld.%03lld", total / 3'600'000, total / 60'000 % 60,
                  total / 1000 % 60, total % 1000);
    return texto;
}

/// Pone separadores de lectura entre fragmentos sin modificarlos.
std::string unir(const std::vector<std::string>& textos) {
    std::string junto = textos.front();
    for (std::size_t i = 1; i < textos.size(); ++i) {
        const auto antes = nucleo::a_caracteres(textos[i - 1]);
        const auto despues = nucleo::a_caracteres(textos[i]);
        const bool pegado = std::u32string_view(U",.;:!?%)]}").find(despues.front()) != std::u32string_view::npos ||
                            std::u32string_view(U"¿¡([{").find(antes.back()) != std::u32string_view::npos;
        junto += (pegado ? "" : " ") + textos[i];
    }
    return junto;
}

std::string con_nombre(const json& quien) {
    const std::string etiqueta = quien["speaker"].get<std::string>();
    const json& nombre = campo(quien, "name");
    return nombre.is_string() ? nombre.get<std::string>() + " (" + etiqueta + ")" : etiqueta;
}

/// Un grupo de filas vecinas de `transcription.json` como una sola fila de lectura.
Fila fila_de(const std::vector<const json*>& grupo) {
    const json& primera = *grupo.front();
    const json& ultima = *grupo.back();
    std::vector<std::string> textos;
    std::size_t solapadas = 0;
    bool ambigua = false;
    for (const json* s : grupo) {
        textos.push_back((*s)["text"].get<std::string>());
        if ((*s)["overlap"] == true) ++solapadas;
        ambigua = ambigua || (*s)["ambiguous"] == true;
    }

    Fila fila;
    fila.voz = primera["speaker"].is_string() ? primera["speaker"].get<std::string>() : std::string();
    fila.hablante = fila.voz.empty() ? "Hablante no identificado" : fila.voz;
    if (primera["name"].is_string() && !primera["name"].get_ref<const std::string&>().empty())
        fila.hablante = primera["name"].get<std::string>() + " (" + fila.hablante + ")";

    fila.detalle = primera["start"].is_null() ? "Sin ubicación temporal verificable"
                                              : marca_tiempo(primera["start"].get<double>()) + " – " +
                                                    marca_tiempo(ultima["end"].get<double>());
    const auto marca = [&](const std::string& que) { fila.detalle += " · " + que; };
    if (!primera["overlap"].is_null() && solapadas > 0)
        marca(solapadas < grupo.size() ? "solapamiento en parte de la intervención" : "solapamiento");
    if (ambigua) marca("atribución ambigua");
    if (campo(primera, "timing") == "segment") marca("resolución temporal por segmento");
    const json& detectados = campo(primera, "speakers_detected");
    if (!detectados.is_null() && (ambigua || (!primera["overlap"].is_null() && solapadas > 0) || detectados.size() != 1)) {
        std::string nombres;
        for (const auto& d : detectados) nombres += (nombres.empty() ? "" : ", ") + con_nombre(d);
        marca("hablantes detectados: " + (nombres.empty() ? std::string("ninguno") : nombres));
    }
    fila.texto = unir(textos);
    return fila;
}

/// El texto tal cual, dentro de HTML.
std::string literal(const std::string& texto) {
    std::string salida;
    for (const char c : texto) {
        switch (c) {
            case '&': salida += "&amp;"; break;
            case '<': salida += "&lt;"; break;
            case '>': salida += "&gt;"; break;
            case '"': salida += "&quot;"; break;
            case '\'': salida += "&#x27;"; break;
            case '\n': salida += "<br>"; break;
            default: salida += c;
        }
    }
    return salida;
}

/// Escapa el formato de Markdown. Un `_` dentro de una palabra no da cursiva: se escapa solo en sus bordes.
std::string escapar(const std::string& texto) {
    const auto caracteres = nucleo::a_caracteres(texto);
    const auto de_palabra = [](char32_t c) { return c == U'_' || nucleo::es_alfanumerico(c); };
    std::u32string salida;
    for (std::size_t i = 0; i < caracteres.size(); ++i) {
        const char32_t c = caracteres[i];
        bool escapa = std::u32string_view(U"\\`*{}[]<>#|").find(c) != std::u32string_view::npos;
        if (c == U'_')
            escapa = i == 0 || !de_palabra(caracteres[i - 1]) || i + 1 == caracteres.size() ||
                     !de_palabra(caracteres[i + 1]);
        if (escapa) salida += U'\\';
        salida += c;
    }
    return nucleo::a_utf8(salida);
}

}  // namespace

Lectura leer(const json& transcripcion) {
    comprobar(transcripcion);
    const json& filas = transcripcion["segments"];
    const auto pisadas = cruzadas(filas);

    std::vector<std::vector<const json*>> grupos;
    bool con_precision = false;
    for (std::size_t i = 0; i < filas.size(); ++i) {
        if (i == 0 || !va_con_la_anterior(filas[i], filas[i - 1], pisadas[i], pisadas[i - 1])) grupos.emplace_back();
        grupos.back().push_back(&filas[i]);
        con_precision = con_precision || !campo(filas[i], "timing").is_null();
    }

    Lectura lectura;
    lectura.avisos.emplace_back("Vista agrupada para lectura. Consultá el original para los límites de cada fragmento.");
    if (con_precision)
        lectura.avisos.emplace_back("Se conserva el orden de reconocimiento aunque no coincida con el temporal.");
    if (grupos.empty()) lectura.avisos.emplace_back("No hay intervenciones transcritas.");
    for (const auto& grupo : grupos) lectura.filas.push_back(fila_de(grupo));
    return lectura;
}

json leer_json(const std::filesystem::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    if (!archivo) throw ErrorLectura("No se pudo abrir " + ruta.filename().string() + ".");
    try {
        return json::parse(archivo);
    } catch (const json::exception&) {
        throw ErrorLectura(ruta.filename().string() + " no es un JSON válido.");
    }
}

Lectura leer_reunion(const std::filesystem::path& carpeta) {
    // Sin audio ya no se puede rehacer: se muestra solo la transcripción que había al borrarlo.
    const json trabajo = anotado(carpeta);
    if (trabajo.is_object() && trabajo.contains("audio_borrado")) {
        const json& registro = trabajo["audio_borrado"];
        const json resultados = registro.is_object() ? registro.value("resultados", json()) : json();
        const json esperada = resultados.is_object() ? resultados.value("transcription.json", json()) : json();
        std::error_code error;
        if (!std::filesystem::is_regular_file(carpeta / "transcription.json", error) ||
            esperada != huella_de(carpeta, "transcription.json"))
            throw ErrorLectura("La transcripción cambió después de borrar el audio: no se muestra.");
    }
    return leer(leer_json(carpeta / "transcription.json"));
}

std::string a_html(const Lectura& lectura) {
    std::string salida = "<h1>Transcripción de la reunión</h1>";
    for (const auto& aviso : lectura.avisos) salida += "\n<p>" + aviso + "</p>";
    for (const auto& fila : lectura.filas)
        salida += "\n<p><b>" + literal(fila.hablante) + "</b><br>" + literal(fila.detalle) + "</p>\n<p>" +
                  literal(fila.texto) + "</p><hr>";
    return salida;
}

std::string a_markdown(const Lectura& lectura) {
    std::string salida = "# Transcripción de la reunión\n\n";
    for (const auto& aviso : lectura.avisos) salida += aviso + "\n\n";
    for (const auto& fila : lectura.filas)
        salida += "**" + escapar(fila.hablante) + "**  \n" + escapar(fila.detalle) + "\n\n" + escapar(fila.texto) +
                  "\n\n---\n\n";
    if (!lectura.filas.empty() || !lectura.avisos.empty()) salida.pop_back();
    return salida;
}

}  // namespace taqui::flujo
