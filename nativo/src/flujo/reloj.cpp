#include "flujo/reloj.h"

#include <ctime>

namespace taqui::flujo {

std::string hora_local(const char* formato) {
    const std::time_t t = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char texto[40];
    return {texto, std::strftime(texto, sizeof texto, formato, &local)};
}

std::string ahora_iso() {
    std::string iso = hora_local("%Y-%m-%dT%H:%M:%S%z");
    if (iso.size() == 24) iso.insert(22, ":");  // -0300 → -03:00
    return iso;
}

}  // namespace taqui::flujo
