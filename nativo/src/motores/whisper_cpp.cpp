// whisper.cpp con los parámetros que se midieron en el experimento E2: los de `whisper-cli -l es -bs 1 -bo 1 -sns -nfa
// -dtw medium -ojf`, que igualan los de openai-whisper. Sin VAD.
// La unión de tokens que parten un carácter es la de whisper-cli (MIT). Licencia: ../../licencias/whisper.cpp.txt
#include <cstdlib>
#include <memory>
#include <string>

#include <ggml-backend.h>
#include <whisper.h>

#include "audio/rutas.h"
#include "motores/whisper.h"

namespace taqui::motores {
namespace {

namespace fs = std::filesystem;

/// whisper.cpp y ggml escriben mucho: no se muestra nada y se guardan solo los errores, para el mensaje.
std::string errores_registrados;

void registrar(ggml_log_level nivel, const char* texto, void*) {
    if (nivel == GGML_LOG_LEVEL_ERROR && errores_registrados.size() < 2000) errores_registrados += texto;
}

void callar() {
    // Ante un fallo interno ggml lanza gdb para escribir una traza: se apaga.
#ifdef _WIN32
    _putenv_s("GGML_NO_BACKTRACE", "1");
#else
    setenv("GGML_NO_BACKTRACE", "1", 0);
#endif
    errores_registrados.clear();
    whisper_log_set(registrar, nullptr);
    ggml_log_set(registrar, nullptr);
}

ErrorMotor fallo(const char* etapa, const std::string& que) {
    return ErrorMotor(etapa, errores_registrados.empty() ? que : que + " whisper.cpp dijo:\n" + errores_registrados);
}

std::vector<Grafica> graficas() {
    callar();
    std::vector<Grafica> lista;
    for (std::size_t i = 0; i < ggml_backend_dev_count(); ++i) {
        const auto placa = ggml_backend_dev_get(i);
        const auto tipo = ggml_backend_dev_type(placa);
        if (tipo != GGML_BACKEND_DEVICE_TYPE_GPU && tipo != GGML_BACKEND_DEVICE_TYPE_IGPU) continue;
        std::size_t libre = 0, total = 0;
        ggml_backend_dev_memory(placa, &libre, &total);  // lo que queda, contando lo que usan otros programas
        lista.push_back({ggml_backend_dev_description(placa), tipo == GGML_BACKEND_DEVICE_TYPE_GPU, std::nullopt});
        if (total > 0) lista.back().libre_mib = libre >> 20;
    }
    return lista;
}

/// Cuántos bytes le faltan al último carácter UTF-8 de `texto`.
bool a_medias(const std::string& texto) {
    std::size_t i = texto.size();
    while (i > 0 && (static_cast<unsigned char>(texto[i - 1]) & 0xC0) == 0x80) --i;
    if (i == 0) return false;
    const auto primero = static_cast<unsigned char>(texto[i - 1]);
    const std::size_t largo = (primero & 0xE0) == 0xC0 ? 2 : (primero & 0xF0) == 0xE0 ? 3 : (primero & 0xF8) == 0xF0 ? 4 : 1;
    return texto.size() - (i - 1) < largo;
}

Decodificacion leer_resultado(whisper_context* contexto) {
    Decodificacion d{{}, {whisper_token_eot(contexto), whisper_token_beg(contexto)}};
    for (int i = 0; i < whisper_full_n_segments(contexto); ++i) {
        SegmentoCrudo s{whisper_full_get_segment_t0(contexto, i) * 10, whisper_full_get_segment_t1(contexto, i) * 10,
                        whisper_full_get_segment_text(contexto, i), {}};
        const int cuantos = whisper_full_n_tokens(contexto, i);
        for (int j = 0; j < cuantos;) {
            const whisper_token_data dato = whisper_full_get_token_data(contexto, i, j++);
            Token t{dato.id, whisper_token_to_str(contexto, dato.id), dato.t_dtw};
            while (j < cuantos && a_medias(t.texto))
                t.texto += whisper_token_to_str(contexto, whisper_full_get_token_id(contexto, i, j++));
            s.tokens.push_back(std::move(t));
        }
        d.segmentos.push_back(std::move(s));
    }
    return d;
}

Decodificacion decodificar(const fs::path& modelo, const std::vector<float>& muestras, std::optional<std::size_t> grafica,
                           const Avance& avance) {
    callar();
    whisper_context_params carga = whisper_context_default_params();
    carga.use_gpu = grafica.has_value();
    carga.gpu_device = static_cast<int>(grafica.value_or(0));
    carga.flash_attn = false;  // con flash_attn, whisper.cpp apaga las marcas DTW y sigue
    carga.dtw_token_timestamps = true;
    carga.dtw_aheads_preset = WHISPER_AHEADS_MEDIUM;
    const std::unique_ptr<whisper_context, decltype(&whisper_free)> contexto(
        whisper_init_from_file_with_params(audio::en_utf8(modelo).c_str(), carga), &whisper_free);
    if (!contexto) throw fallo("modelo", "No se pudo cargar el modelo de Whisper.");
    // Si la placa no arranca, whisper.cpp sigue en CPU sin avisar: se corta, para no decir que usó la placa.
    if (grafica && errores_registrados.find("failed to initialize") != std::string::npos)
        throw fallo("dispositivo", "No se pudo usar la placa de video.");

    whisper_full_params p = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    p.language = "es";
    p.greedy.best_of = 1;
    p.suppress_nst = true;
    p.token_timestamps = true;  // lo enciende -ojf
    p.print_progress = false;
    if (avance) {
        p.progress_callback = [](whisper_context*, whisper_state*, int porcentaje, void* quien) {
            (*static_cast<const Avance*>(quien))(porcentaje);
        };
        p.progress_callback_user_data = const_cast<Avance*>(&avance);
    }
    if (whisper_full(contexto.get(), p, muestras.data(), static_cast<int>(muestras.size())) != 0)
        throw fallo("ejecucion", "whisper.cpp no pudo transcribir el audio.");
    return leer_resultado(contexto.get());
}

}  // namespace

MotorWhisper motor_whisper() {
    return {graficas, [](const fs::path& modelo, const std::vector<float>& muestras, std::optional<std::size_t> grafica,
                         const Avance& avance) {
                try {
                    return decodificar(modelo, muestras, grafica, avance);
                } catch (const ErrorMotor&) {
                    throw;
                } catch (const std::exception& e) {  // Vulkan avisa con sus propias excepciones
                    throw fallo("ejecucion", e.what());
                }
            }};
}

}  // namespace taqui::motores
