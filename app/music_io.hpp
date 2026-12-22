#pragma once

#include "app/music_synth.hpp"

#include <string>

namespace edgecase::app {

[[nodiscard]] bool save_music_track_file(
    const std::string& dir,
    MusicTrackId id,
    const MusicTrackDef& def,
    std::string* out_path = nullptr);

// Overlay loader: merges present JSON fields onto caller's pre-populated out_def,
// leaving out_def untouched and returning false on missing/corrupt/non-object JSON.
[[nodiscard]] bool load_music_track_file(const std::string& path, MusicTrackDef& out_def);

void autoload_music_bank(const std::string& dir, MusicBank& bank);

}  // namespace edgecase::app
