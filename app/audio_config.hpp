#pragma once

#include "app/audio.hpp"

#include <string>

namespace edgecase::app {

[[nodiscard]] bool save_audio_config_file(const std::string& path, const AudioSettings& cfg);
[[nodiscard]] bool load_audio_config_file(const std::string& path, AudioSettings& out_cfg);

}  // namespace edgecase::app
