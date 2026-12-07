#pragma once

#include <stdexcept>

namespace taqui::audio {

/// Un audio que no se puede usar, o una importación que no se pudo completar.
struct ErrorAudio : std::runtime_error {
    using std::runtime_error::runtime_error;
};

}  // namespace taqui::audio
