#pragma once

#include "app/music_synth.hpp"

namespace edgecase::app {

class FeelAudio;
struct LabUiState;

struct MusicEditorState {
    bool active{false};
    MusicTrackId selected_track{MusicTrackId::ForgePulse};
    bool override_intensity{true};  // Default forced Normal so Studio edits are crisp from Training Lab
    MusicIntensity audition_intensity{MusicIntensity::Normal};
};

void draw_music_editor_studio_tab(FeelAudio& audio, LabUiState& ui);

void draw_music_editor_bottom_timeline(
    FeelAudio& audio,
    LabUiState& ui,
    float disp_w,
    float disp_h,
    float right_drawer_w);

}  // namespace edgecase::app
