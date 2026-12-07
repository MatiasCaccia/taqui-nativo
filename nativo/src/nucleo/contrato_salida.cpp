// Contratos de `transcription.json` y `speakers.json`: mismas reglas que src/asociacion/contrato.py.
#include "nucleo/contrato.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>

#include "nucleo/reglas.h"
#include "nucleo/segmentos.h"
#include "nucleo/texto.h"
#include "nucleo/tiempos.h"

namespace taqui::nucleo {
namespace {

using nlohmann::json;
using namespace reglas;
using Etiquetas = std::set<std::string>;
using Violaciones = std::vector<std::string>;

constexpr const char* campos_historicos[] = {"start", "end", "speaker", "name", "text", "overlap", "ambiguous"};
constexpr const char* campos_nuevos[] = {"timing", "speakers_detected", "source"};

/// El campo, o nulo si no está.
const json& campo(const json& objeto, const char* clave) {
    static const json nulo;
    const auto it = objeto.find(clave);
    return it == objeto.end() ? nulo : *it;
}

bool es_verdadero(const json& valor) { return valor.is_boolean() && valor.get<bool>(); }
bool es_falso(const json& valor) { return valor.is_boolean() && !valor.get<bool>(); }

bool nombre_valido(const json& nombre) {
    return nombre.is_null() || (nombre.is_string() && !en_blanco(nombre.get_ref<const std::string&>()));
}

bool voz_conocida(const json& voz, const Etiquetas& etiquetas) {
    return voz.is_string() && etiquetas.count(voz.get_ref<const std::string&>()) > 0;
}

bool texto_publicable(const json& texto) {
    if (!texto.is_string()) return false;
    const auto caracteres = a_caracteres(texto.get_ref<const std::string&>());
    return !caracteres.empty() && !es_espacio(caracteres.front()) && !es_espacio(caracteres.back());
}

/// Un formato es el actual si alguna fila trae alguno de los campos que el anterior no tenía.
bool es_formato_actual(const json& filas) {
    return std::any_of(filas.begin(), filas.end(), [](const json& fila) {
        return fila.is_object() && std::any_of(std::begin(campos_nuevos), std::end(campos_nuevos),
                                               [&](const char* clave) { return fila.contains(clave); });
    });
}

void campos_de_la_fila(const json& fila, bool actual, const std::string& lugar, Violaciones& violaciones) {
    std::vector<std::string_view> esperados(std::begin(campos_historicos), std::end(campos_historicos));
    if (actual) esperados.insert(esperados.end(), std::begin(campos_nuevos), std::end(campos_nuevos));
    for (const auto& presente : fila.items())
        if (std::find(esperados.begin(), esperados.end(), presente.key()) == esperados.end())
            violaciones.push_back(lugar + ": campo no permitido '" + presente.key() + "'");
    for (const auto esperado : esperados)
        if (!fila.contains(esperado))
            violaciones.push_back(lugar + ": falta el campo '" + std::string(esperado) + "'");
}

/// `start`, `end` y `overlap` de una fila que dice tener tiempos. `inicio_previo` solo cuenta en el formato anterior.
void tiempos_de_la_fila(const json& fila, bool actual, double duracion_s, std::optional<double>& inicio_previo,
                        const std::string& lugar, Violaciones& violaciones) {
    for (const char* clave : {"start", "end"}) {
        const auto valor = numero(fila, clave);
        if (!valor)
            violaciones.push_back(lugar + ": '" + clave + "' no es un número finito (" + escrito(campo(fila, clave)) +
                                  ")");
        else if (!a_lo_sumo_tres_decimales(*valor))
            violaciones.push_back(lugar + ": '" + clave + "'=" + escrito(*valor) + " tiene más de 3 decimales");
    }
    const auto inicio = numero(fila, "start");
    const auto fin = numero(fila, "end");
    if (inicio && fin) {
        if (!(0 <= *inicio && *inicio < *fin)) violaciones.push_back(lugar + ": no cumple 0 <= start < end");
        if (*fin > duracion_s)
            violaciones.push_back(lugar + ": end=" + escrito(*fin) + " supera la duración del audio (" +
                                  escrito(duracion_s) + " s)");
        if (!actual && inicio_previo && *inicio < *inicio_previo)
            violaciones.push_back(lugar + ": rompe el orden por start");
        inicio_previo = inicio;
    }
    if (!campo(fila, "overlap").is_boolean()) violaciones.push_back(lugar + ": 'overlap' no es booleano");
}

/// `speakers_detected` y su relación con la voz atribuida.
void detectados_de_la_fila(const json& fila, const Etiquetas& etiquetas, const std::string& lugar,
                           Violaciones& violaciones) {
    const json& voz = campo(fila, "speaker");
    const json& detectados = campo(fila, "speakers_detected");
    std::vector<std::string> voces;
    if (!detectados.is_array()) {
        violaciones.push_back(lugar + ": speakers_detected debe ser una lista");
        return;
    }
    for (const auto& detectado : detectados) {
        if (!detectado.is_object() || detectado.size() != 2 || !detectado.contains("speaker") ||
            !detectado.contains("name") || !voz_conocida(detectado["speaker"], etiquetas) ||
            !nombre_valido(detectado["name"])) {
            violaciones.push_back(lugar + ": hablante detectado inválido");
            continue;
        }
        voces.push_back(detectado["speaker"].get<std::string>());
        if (detectado["speaker"] == voz && detectado["name"] != campo(fila, "name"))
            violaciones.push_back(lugar + ": nombre discordante para el hablante atribuido");
    }
    if (std::adjacent_find(voces.begin(), voces.end(), std::greater_equal<>()) != voces.end())
        violaciones.push_back(lugar + ": hablantes detectados repetidos o desordenados");
    if (!voz.is_null() && es_falso(campo(fila, "ambiguous")) &&
        std::none_of(voces.begin(), voces.end(), [&](const std::string& v) { return voz == v; }))
        violaciones.push_back(lugar + ": atribución inequívoca sin actividad detectada");
    if (campo(fila, "timing") == "segment" && !voz.is_null() &&
        (voces.size() != 1 || voz != voces.front() || !es_falso(campo(fila, "ambiguous"))))
        violaciones.push_back(lugar + ": atribución por segmento no exclusiva");
}

/// Un tramo del texto de un segmento de `asr.json`, y la fila que lo publica.
struct Fragmento {
    std::size_t desde, hasta;
    const json* fila;
};

struct Fuente {
    std::uint64_t segmento, desde, hasta;
};

/// `source`, si está bien formado: tres enteros, con `0 <= start < end` y `segment >= 0`.
std::optional<Fuente> fuente(const json& valor) {
    if (!valor.is_object() || valor.size() != 3) return std::nullopt;
    for (const char* clave : {"segment", "start", "end"}) {
        const json& entero = campo(valor, clave);
        // Al leer un JSON, un entero sin signo es exactamente un entero no negativo.
        if (!entero.is_number_integer() || (!entero.is_number_unsigned() && entero.get<std::int64_t>() < 0))
            return std::nullopt;
    }
    const Fuente leida{valor["segment"].get<std::uint64_t>(), valor["start"].get<std::uint64_t>(),
                       valor["end"].get<std::uint64_t>()};
    if (leida.desde >= leida.hasta) return std::nullopt;
    return leida;
}

/// Si el valor de la fila es el que corresponde. `true` y `false` valen 1 y 0, como en Python.
bool mismo_tiempo(const json& valor, std::optional<Ms> esperado) {
    if (!esperado) return valor.is_null();
    if (valor.is_boolean()) return (valor.get<bool>() ? 1.0 : 0.0) == segundos(*esperado);
    return valor.is_number() && valor.get<double>() == segundos(*esperado);
}

bool mismo_intervalo(const json& fila, std::optional<Intervalo> esperado) {
    return mismo_tiempo(campo(fila, "start"), esperado ? std::optional(esperado->ini) : std::nullopt) &&
           mismo_tiempo(campo(fila, "end"), esperado ? std::optional(esperado->fin) : std::nullopt);
}

/// Las filas de un segmento tienen que partir su texto sin cambiarlo, con los tiempos que salen de `asr.json`.
void particion(const Segmento& segmento, std::uint64_t indice, const std::vector<Fragmento>& fragmentos,
               Violaciones& violaciones) {
    const std::u32string_view texto = segmento.texto;
    const auto tajada = [&](std::size_t desde, std::size_t hasta) {
        desde = std::min(desde, texto.size());
        hasta = std::min(hasta, texto.size());
        return desde < hasta ? texto.substr(desde, hasta - desde) : std::u32string_view();
    };
    const auto solo_espacios = [](std::u32string_view tramo) {
        return std::all_of(tramo.begin(), tramo.end(), es_espacio);
    };
    const std::string del_segmento = " del segmento " + std::to_string(indice);
    const auto palabras = alinear(segmento);

    std::size_t cursor = 0;
    std::optional<Ms> ultimo_inicio;
    for (const auto& [desde, hasta, fila] : fragmentos) {
        const json& publicado = campo(*fila, "text");
        if (desde < cursor || hasta > texto.size() || !solo_espacios(tajada(cursor, desde)) || !publicado.is_string() ||
            a_caracteres(publicado.get_ref<const std::string&>()) != tajada(desde, hasta))
            violaciones.push_back("source: cobertura textual inválida" + del_segmento);
        cursor = hasta;

        const json& precision = campo(*fila, "timing");
        if (precision == "word") {
            std::optional<std::size_t> primera, ultima;
            for (std::size_t j = 0; palabras && j < palabras->size(); ++j) {
                if ((*palabras)[j].desde == desde) primera = j;
                if ((*palabras)[j].hasta == hasta) ultima = j;
            }
            if (!primera || !ultima || *primera > *ultima) {
                violaciones.push_back("source: palabras sin correspondencia en el segmento " + std::to_string(indice));
                continue;
            }
            Intervalo total = segmento.palabras[*primera].intervalo;
            for (std::size_t j = *primera; j <= *ultima; ++j) {
                total.ini = std::min(total.ini, segmento.palabras[j].intervalo.ini);
                total.fin = std::max(total.fin, segmento.palabras[j].intervalo.fin);
            }
            if (!mismo_intervalo(*fila, total))
                violaciones.push_back("source: intervalo de palabra discordante en el segmento " +
                                      std::to_string(indice));
            if (ultimo_inicio && total.ini < *ultimo_inicio)
                violaciones.push_back("source: orden temporal contradictorio en el segmento " + std::to_string(indice));
            ultimo_inicio = total.ini;
        } else if (precision == "segment" || precision == "unknown") {
            const auto respaldo = intervalo_confiable(segmento);
            if (fragmentos.size() != 1 || !mismo_intervalo(*fila, respaldo) ||
                (precision == "unknown") != !respaldo.has_value())
                violaciones.push_back("source: respaldo discordante en el segmento " + std::to_string(indice));
        }
    }
    if (!solo_espacios(tajada(cursor, texto.size())))
        violaciones.push_back("source: texto final no cubierto" + del_segmento);
}

/// Si una fila del formato anterior tiene lo que la app lee de ella.
bool se_puede_leer(const json& fila) {
    if (!fila.is_object()) return false;
    const auto inicio = numero(fila, "start");
    const auto fin = numero(fila, "end");
    const auto texto_o_nada = [&](const char* clave) {
        return campo(fila, clave).is_null() || campo(fila, clave).is_string();
    };
    return inicio && fin && 0 <= *inicio && *inicio < *fin && texto_con_contenido(fila, "text") &&
           texto_o_nada("speaker") && texto_o_nada("name") && campo(fila, "overlap").is_boolean() &&
           campo(fila, "ambiguous").is_boolean();
}

}  // namespace

std::vector<std::string> violaciones_transcripcion(const json& datos, double duracion_s, const Etiquetas& etiquetas,
                                                   const json* asr) {
    if (!datos.is_object()) return {"raíz: no es un objeto JSON"};
    Violaciones violaciones;
    campos_no_permitidos(datos, {"segments"}, "raíz", violaciones);
    if (!campo(datos, "segments").is_array()) {
        violaciones.emplace_back("raíz: 'segments' falta o no es una lista");
        return violaciones;
    }
    const json& filas = datos["segments"];
    const bool actual = es_formato_actual(filas);

    std::map<std::uint64_t, std::vector<Fragmento>> fuentes;  // por segmento de asr.json
    std::optional<double> inicio_previo;
    std::optional<Fuente> fuente_previa;
    for (std::size_t i = 0; i < filas.size(); ++i) {
        const std::string lugar = "segments[" + std::to_string(i) + "]";
        const auto falla = [&](const std::string& que) { violaciones.push_back(lugar + ": " + que); };
        const json& fila = filas[i];
        if (!fila.is_object()) {
            falla("no es un objeto");
            continue;
        }
        campos_de_la_fila(fila, actual, lugar, violaciones);

        const json& precision = campo(fila, "timing");
        const bool desconocido = actual && precision == "unknown";
        if (actual && precision != "word" && precision != "segment" && precision != "unknown") falla("timing inválido");
        if (desconocido) {
            bool con_evidencia = !es_verdadero(campo(fila, "ambiguous"));
            for (const char* clave : {"start", "end", "speaker", "name", "overlap", "speakers_detected"})
                con_evidencia = con_evidencia || !campo(fila, clave).is_null();
            if (con_evidencia) falla("evidencia incompatible con timing unknown");
        } else {
            tiempos_de_la_fila(fila, actual, duracion_s, inicio_previo, lugar, violaciones);
        }

        const json& voz = campo(fila, "speaker");
        if (!voz.is_null() && !voz_conocida(voz, etiquetas))
            falla("'speaker'=" + escrito(voz) + " no está en diarization.json");
        if (!nombre_valido(campo(fila, "name"))) falla("'name' vacío o no es texto");
        if (!texto_publicable(campo(fila, "text"))) falla("'text' vacío o con espacios en los extremos");
        if (!campo(fila, "ambiguous").is_boolean()) falla("'ambiguous' no es booleano");
        if (!actual) continue;

        if (voz.is_null() && (!campo(fila, "name").is_null() || !es_verdadero(campo(fila, "ambiguous"))))
            falla("atribución nula incompatible con name o ambiguous");
        if (!desconocido) detectados_de_la_fila(fila, etiquetas, lugar, violaciones);

        const auto origen = fuente(campo(fila, "source"));
        if (!origen) {
            falla("source inválido");
            continue;
        }
        if (fuente_previa && (origen->segmento < fuente_previa->segmento ||
                              (origen->segmento == fuente_previa->segmento && origen->desde < fuente_previa->hasta)))
            falla("source desordenado o superpuesto");
        fuente_previa = origen;
        fuentes[origen->segmento].push_back(
            {static_cast<std::size_t>(origen->desde), static_cast<std::size_t>(origen->hasta), &fila});
    }

    if (!asr) return violaciones;
    if (!actual) {
        violaciones.emplace_back("source: falta el contrato actual de trazabilidad");
        return violaciones;
    }
    const json& originales = asr->at("segments");
    if (fuentes.size() != originales.size() || (!fuentes.empty() && fuentes.rbegin()->first >= originales.size()))
        violaciones.emplace_back("source: no cubre exactamente los segmentos de ASR");
    for (const auto& [indice, fragmentos] : fuentes)
        if (indice < originales.size())
            particion(normalizar(originales[static_cast<std::size_t>(indice)], duracion_s), indice, fragmentos,
                      violaciones);
    return violaciones;
}

std::vector<std::string> violaciones_completado(const json& datos) {
    if (!datos.is_object() || !campo(datos, "segments").is_array())
        return {"raíz: la transcripción debe contener una lista 'segments'"};
    const json& filas = datos["segments"];
    if (filas.empty()) return {"raíz: la transcripción no contiene intervenciones"};

    if (es_formato_actual(filas)) {
        // Sin diarización ni audio a mano: valen las voces que la propia transcripción nombra, sin límite de duración.
        Etiquetas etiquetas;
        const auto anotar = [&](const json& item) {
            if (item.is_object() && campo(item, "speaker").is_string())
                etiquetas.insert(item["speaker"].get<std::string>());
        };
        for (const auto& fila : filas) {
            anotar(fila);
            if (fila.is_object() && campo(fila, "speakers_detected").is_array())
                for (const auto& detectado : fila["speakers_detected"]) anotar(detectado);
        }
        return violaciones_transcripcion(datos, std::numeric_limits<double>::infinity(), etiquetas);
    }

    Violaciones violaciones;
    for (std::size_t i = 0; i < filas.size(); ++i)
        if (!se_puede_leer(filas[i]))
            violaciones.push_back("segments[" + std::to_string(i) + "]: intervención inválida");
    return violaciones;
}

std::vector<std::string> violaciones_speakers(const json& datos, double duracion_s, const Etiquetas& etiquetas) {
    if (!datos.is_object()) return {"raíz: no es un objeto JSON"};
    Violaciones violaciones;
    for (const auto& etiqueta : etiquetas)
        if (!datos.contains(etiqueta)) violaciones.push_back("raíz: falta la etiqueta '" + etiqueta + "'");
    for (const auto& ficha : datos.items())
        if (!etiquetas.count(ficha.key()))
            violaciones.push_back("raíz: la etiqueta '" + ficha.key() + "' no está en diarization.json");

    for (const auto& ficha : datos.items()) {
        const std::string& etiqueta = ficha.key();
        const json& valor = ficha.value();
        if (!valor.is_object()) {
            violaciones.push_back(etiqueta + ": no es un objeto");
            continue;
        }
        campos_no_permitidos(valor, {"name", "clip_start", "clip_end"}, etiqueta, violaciones);
        for (const char* clave : {"name", "clip_start", "clip_end"})
            if (!valor.contains(clave)) violaciones.push_back(etiqueta + ": falta el campo '" + clave + "'");
        if (!nombre_valido(campo(valor, "name")))
            violaciones.push_back(etiqueta + ": 'name' vacío o no es texto (" + escrito(valor["name"]) + ")");
        for (const char* clave : {"clip_start", "clip_end"}) {
            const auto tiempo = numero(valor, clave);
            if (!tiempo)
                violaciones.push_back(etiqueta + ": '" + clave + "' no es un número finito (" +
                                      escrito(campo(valor, clave)) + ")");
            else if (!a_lo_sumo_tres_decimales(*tiempo))
                violaciones.push_back(etiqueta + ": '" + clave + "'=" + escrito(*tiempo) + " tiene más de 3 decimales");
        }
        const auto inicio = numero(valor, "clip_start");
        const auto fin = numero(valor, "clip_end");
        if (inicio && fin) {
            if (*inicio < 0 || !(*inicio < *fin))
                violaciones.push_back(etiqueta + ": no cumple 0 <= clip_start < clip_end (clip_start=" +
                                      escrito(*inicio) + ", clip_end=" + escrito(*fin) + ")");
            if (*fin > duracion_s)
                violaciones.push_back(etiqueta + ": clip_end=" + escrito(*fin) + " supera la duración del audio (" +
                                      escrito(duracion_s) + " s)");
        }
    }
    return violaciones;
}

}  // namespace taqui::nucleo
