#pragma once

#include <string>

namespace taqui::flujo {

/// La hora local de ahora con `strftime`.
std::string hora_local(const char* formato);

/// Ahora, con su huso, como `datetime.isoformat(timespec="seconds")`.
std::string ahora_iso();

}  // namespace taqui::flujo
