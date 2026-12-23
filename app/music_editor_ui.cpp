#include "app/music_editor_ui.hpp"

#include "app/audio.hpp"
#include "app/debug_ui.hpp"
#include "app/music_io.hpp"
#include "app/ui_theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace edgecase::app {

namespace {

constexpr const char* kTrackSlotLabels[kMusicTrackCount] = {
    "Forge Pulse (Arena)",
    "Neon Drift (Dreamscape)",
    "Hexgrid Overdrive (FinalGrid)",
    "Citadel Surge (Spire)",
    "Circuit Bit (Custom)",
};

constexpr const char* kKeyRootLabels[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
};

constexpr const char* kLayerLabels[kMusicLayerCount] = {
    "Kick", "Snare", "Hats", "Bass", "Plucks", "Arp", "Lead",
};

[[nodiscard]] int8_t cycle_melodic_preset(int8_t cur, MusicLayer layer) noexcept {
    if (layer == MusicLayer::Plucks) {
        if (cur < 0) return 0;
        if (cur < 2) return 2;
        if (cur < 4) return 4;
        if (cur < 7) return 7;
        return kMusicRest;
    }
    if (layer == MusicLayer::Bass) {
        if (cur < 0) return 0;
        if (cur < 4) return 4;
        if (cur < 7) return 7;
        return kMusicRest;
    }
    // Arp & Lead: clean pentatonic/triad chord-tone cycle
    if (cur < 0) return 7;
    if (cur < 9) return 9;
    if (cur < 11) return 11;
    if (cur < 14) return 14;
    return kMusicRest;
}

[[nodiscard]] std::string format_melodic_cell(
    const MusicTrackDef& tr,
    MusicLayer layer,
    int8_t degree,
    uint8_t active_bar) {
    if (degree < 0) {
        return "-";
    }
    if (layer == MusicLayer::Plucks) {
        char buf[8]{};
        std::snprintf(buf, sizeof(buf), "C%d", static_cast<int>(degree) + 1);
        return std::string(buf);
    }
    int base_deg = static_cast<int>(degree);
    int oct_shift = 0;
    if (layer == MusicLayer::Bass) {
        base_deg += static_cast<int>(tr.chord_roots[active_bar & 3u]);
        oct_shift = (tr.root_midi >= 55u) ? -12 : 0;
    } else if (layer == MusicLayer::Lead) {
        base_deg += 7;
    }
    const int midi = music_scale_degree_to_midi(tr.root_midi, tr.scale, base_deg) + oct_shift;
    static constexpr const char* kShortNote[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
    };
    const int semi = std::clamp(midi, 0, 127) % 12;
    return std::string(kShortNote[semi]);
}

void push_track_edit(FeelAudio& audio, LabUiState& ui, MusicTrackId tid) {
    const std::size_t idx = static_cast<std::size_t>(tid);
    sanitize_music_track_def(ui.music_bank.tracks[idx]);
    audio.set_music_track_def(tid, ui.music_bank.tracks[idx]);
}

}  // namespace

void draw_music_editor_studio_tab(FeelAudio& audio, LabUiState& ui) {
    MusicEditorState& ed = ui.music_editor;
    const std::size_t tidx = std::min<std::size_t>(
        static_cast<std::size_t>(ed.selected_track), kMusicTrackCount - 1u);
    ed.selected_track = static_cast<MusicTrackId>(tidx);
    MusicTrackDef& tr = ui.music_bank.tracks[tidx];
    bool edited = false;

    // 1. Track Selection, Live Mode Audition & File Persistence
    if (ui::begin_card("##MusicAuditionCard", "TRACK & LIVE MODE AUDITION", &ui.fonts)) {
        int track_int = static_cast<int>(tidx);
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::Combo("Track##MusTrk", &track_int, kTrackSlotLabels, static_cast<int>(kMusicTrackCount))) {
            ed.selected_track = static_cast<MusicTrackId>(
                std::clamp(track_int, 0, static_cast<int>(kMusicTrackCount) - 1));
            audio.set_music_track(ed.selected_track, 0u);
        }

        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Audition Mode (one timeline mirrors all modes):");
        if (ui::toggle_pill("Auto", !ed.override_intensity, true)) {
            ed.override_intensity = false;
        }
        const MusicIntensity modes[5] = {
            MusicIntensity::Mellow,
            MusicIntensity::Normal,
            MusicIntensity::Tension,
            MusicIntensity::Climax,
            MusicIntensity::Victory,
        };
        const char* mode_lbls[5] = {"Mellow", "Normal", "Tension", "Climax", "Victory"};
        for (int m = 0; m < 5; ++m) {
            if (m != 2) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            const bool active_m = ed.override_intensity && (ed.audition_intensity == modes[m]);
            if (ui::toggle_pill(mode_lbls[m], active_m, true)) {
                ed.override_intensity = true;
                ed.audition_intensity = modes[m];
            }
        }

        ImGui::Spacing();
        if (ui::primary_button("Test Beat Drop", ImVec2(126.0f, 26.0f), true)) {
            ed.override_intensity = true;
            ed.audition_intensity = MusicIntensity::Climax;
            audio.set_music_track(ed.selected_track, 0u);
            audio.trigger_music_beat_drop();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::ghost_button("Restart Song", ImVec2(98.0f, 26.0f), true)) {
            audio.restart_music_bar();
        }

        ImGui::Spacing();
        if (ui::primary_button("Save Track JSON", ImVec2(126.0f, 24.0f), true)) {
            std::string saved_path{};
            if (save_music_track_file("data/music", ed.selected_track, tr, &saved_path)) {
                ui.studio_status_msg = "Saved music track: " + saved_path;
            } else {
                ui.studio_status_msg = "Failed to save music track JSON!";
            }
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::danger_button("Reset Default", ImVec2(104.0f, 24.0f), true)) {
            const MusicBank def_bank = MusicBank::defaults();
            tr = def_bank.tracks[tidx];
            edited = true;
            ui.studio_status_msg = "Reset track to factory default.";
        }
        if (!ed.active) {
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::ghost_button("Open Timeline", ImVec2(0.0f, 24.0f), true)) {
                ed.active = true;
            }
        }
    }
    ui::end_card();

    // 2. Tempo, Key, Scale & 4-Bar Diatonic Chord Progression
    if (ui::begin_card("##MusicTheoryCard", "TEMPO, KEY & 4-BAR CHORDS", &ui.fonts)) {
        ImGui::SetNextItemWidth(170.0f);
        if (ImGui::SliderFloat("BPM##MusBpm", &tr.bpm, 85.0f, 155.0f, "%.0f")) {
            edited = true;
        }

        int key_idx = std::clamp(static_cast<int>(tr.root_midi) - 48, 0, 11);
        ImGui::SetNextItemWidth(76.0f);
        if (ImGui::Combo("Key##MusKey", &key_idx, kKeyRootLabels, 12)) {
            tr.root_midi = static_cast<uint8_t>(48 + key_idx);
            edited = true;
        }
        ImGui::SameLine(0.0f, 10.0f);
        const char* scale_names[2] = {"Natural Minor", "Dorian"};
        int sc_idx = static_cast<int>(tr.scale);
        ImGui::SetNextItemWidth(122.0f);
        if (ImGui::Combo("Scale##MusSc", &sc_idx, scale_names, 2)) {
            tr.scale = static_cast<MusicScale>(std::clamp(sc_idx, 0, 1));
            edited = true;
        }

        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "4-Bar Chord Progression (in-key):");
        for (std::size_t b = 0u; b < kMusicChordBars; ++b) {
            if (b > 0u) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            ImGui::PushID(static_cast<int>(b));
            const int cur_c = static_cast<int>(tr.chord_roots[b] % 7u);
            const char* cur_lbl = music_chord_roman_label(tr.scale, tr.chord_roots[b]);
            ImGui::SetNextItemWidth(68.0f);
            if (ImGui::BeginCombo("##ChBar", cur_lbl)) {
                for (uint8_t d = 0u; d < 7u; ++d) {
                    const int cmidi = music_scale_degree_to_midi(tr.root_midi, tr.scale, static_cast<int>(d));
                    char opt[24]{};
                    std::snprintf(
                        opt, sizeof(opt), "%s (%s)",
                        music_chord_roman_label(tr.scale, d),
                        kKeyRootLabels[std::clamp(cmidi, 0, 127) % 12]);
                    if (ImGui::Selectable(opt, static_cast<int>(d) == cur_c)) {
                        tr.chord_roots[b] = d;
                        edited = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
    }
    ui::end_card();

    // 3. Per-Layer Mixer (Mute + Level + Active Mode Indicator) & Synth Tone Macros
    if (ui::begin_card("##MusicMixerCard", "LAYER MIXER & SYNTH TONE", &ui.fonts)) {
        const MusicPlaybackSnapshot snap = audio.music_playback_snapshot();
        for (std::size_t l = 0u; l < kMusicLayerCount; ++l) {
            const auto layer = static_cast<MusicLayer>(l);
            const bool mode_active = is_layer_active_in_intensity(layer, snap.intensity);
            const bool is_muted = (tr.layer_muted[l] != 0u);
            ImGui::PushID(static_cast<int>(100u + l));

            // Active-in-mode indicator dot
            const ImVec2 dot_p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(10.0f, 18.0f));
            const ui::UiColor dot_col =
                is_muted ? ui::kBorderStrong
                         : (mode_active ? ui::kAccentOrange : ui::kTextMuted.with_alpha(0.35f));
            ImGui::GetWindowDrawList()->AddCircleFilled(
                ImVec2(dot_p.x + 5.0f, dot_p.y + 9.0f), 3.6f, ui::to_col32(dot_col), 10);

            ImGui::SameLine(0.0f, 4.0f);
            if (ui::toggle_pill("M", is_muted, true)) {
                tr.layer_muted[l] = is_muted ? 0u : 1u;
                edited = true;
            }
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::SetNextItemWidth(148.0f);
            if (ImGui::SliderFloat(kLayerLabels[l], &tr.layer_gain[l], 0.0f, 1.0f, "%.2f")) {
                edited = true;
            }
            ImGui::PopID();
        }

        ImGui::Separator();
        ImGui::SetNextItemWidth(155.0f);
        if (ImGui::SliderFloat("Bass Warmth (Hz)", &tr.bass_warmth_hz, 280.0f, 2200.0f, "%.0f")) {
            edited = true;
        }
        ImGui::SetNextItemWidth(155.0f);
        if (ImGui::SliderFloat("Bass Grit (Q)", &tr.bass_grit_q, 0.70f, 2.60f, "%.2f")) {
            edited = true;
        }
        ImGui::SetNextItemWidth(155.0f);
        if (ImGui::SliderFloat("Pluck Echo", &tr.pluck_echo_mix, 0.0f, 0.65f, "%.2f")) {
            edited = true;
        }
    }
    ui::end_card();

    // 4. One-Click Robot Announcer Voice Preview
    if (ui::begin_card("##MusicAnnouncerCard", "ANNOUNCER PREVIEW", &ui.fonts)) {
        const bool voice_off = ui.audio_settings.master_muted || !ui.audio_settings.announcer_enabled;
        if (voice_off) {
            ImGui::TextColored(
                ui::to_imvec4(ui::kAccentAmber),
                "Unmute & enable Announcer in Display & Audio to hear previews.");
        }
        constexpr AnnouncerCue kCues[5] = {
            AnnouncerCue::Fight,
            AnnouncerCue::KO,
            AnnouncerCue::FinalTwo,
            AnnouncerCue::LastStock,
            AnnouncerCue::Game,
        };
        for (int i = 0; i < 5; ++i) {
            if (i != 0 && i != 3) {
                ImGui::SameLine(0.0f, 5.0f);
            }
            if (ui::ghost_button(announcer_cue_label(kCues[i]), ImVec2(0.0f, 24.0f), true)) {
                audio.trigger_announcer(kCues[i]);
            }
        }
    }
    ui::end_card();

    if (edited) {
        push_track_edit(audio, ui, ed.selected_track);
    }
}

void draw_music_editor_bottom_timeline(
    FeelAudio& audio,
    LabUiState& ui,
    float disp_w,
    float disp_h,
    float right_drawer_w) {
    MusicEditorState& ed = ui.music_editor;
    if (!ed.active) {
        return;
    }

    const std::size_t tidx = std::min<std::size_t>(
        static_cast<std::size_t>(ed.selected_track), kMusicTrackCount - 1u);
    MusicTrackDef& tr = ui.music_bank.tracks[tidx];
    const MusicPlaybackSnapshot snap = audio.music_playback_snapshot();

    const float pf_x = (ui.ui_viewport.w > 0) ? static_cast<float>(ui.ui_viewport.x) : 0.0f;
    const float pf_y = (ui.ui_viewport.h > 0) ? static_cast<float>(ui.ui_viewport.y) : 0.0f;
    const float dock_h = 228.0f;
    const float margin = 10.0f;
    const float avail_w = std::max(460.0f, disp_w - right_drawer_w - margin * (right_drawer_w > 0.0f ? 3.0f : 2.0f));
    const ImVec2 pos(pf_x + margin, pf_y + std::max(40.0f, disp_h - dock_h - margin));

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(avail_w, dock_h), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.95f);

    const ImGuiWindowFlags wflags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;

    bool edited = false;
    if (ImGui::Begin("##MusicTimelineDock", nullptr, wflags)) {
        // Header strip
        ui::badge_pill("MUSIC TIMELINE", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", tr.name);
        ImGui::SameLine(0.0f, 10.0f);
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(
                ui::to_imvec4(ui::kAccentAmber),
                "Bar %u/4  Step %02u/16  %.0f BPM",
                static_cast<unsigned>(snap.bar_index + 1u),
                static_cast<unsigned>(snap.step_index + 1u),
                static_cast<double>(snap.effective_bpm));
        }
        ImGui::SameLine(0.0f, 8.0f);
        ui::badge_pill(
            snap.in_riser ? "RISER" : music_intensity_name(snap.intensity),
            snap.intensity == MusicIntensity::Climax ? ui::kAccentOrange : ui::kBgInput,
            snap.intensity == MusicIntensity::Climax ? ui::kBgVoid : ui::kTextSecondary,
            &ui.fonts, true);

        ImGui::SameLine(0.0f, 10.0f);
        ImGui::TextColored(
            ui::to_imvec4(ui::kTextMuted),
            "L-Click: Edit/Cycle | R-Click: Clear | Wheel: Pitch In-Key");

        const float close_x = ImGui::GetWindowWidth() - 62.0f;
        if (close_x > ImGui::GetCursorPosX() + 8.0f) {
            ImGui::SameLine(close_x);
        } else {
            ImGui::SameLine();
        }
        if (ui::ghost_button("Close##MusTl", ImVec2(52.0f, 20.0f), true)) {
            ed.active = false;
        }

        ImGui::Separator();

        // 7-Lane x 16-Step Scale-Locked Pattern Grid
        const float label_w = 72.0f;
        const float gap_x = 3.0f;
        const float beat_extra = 6.0f;
        const float grid_avail = std::max(280.0f, ImGui::GetContentRegionAvail().x - label_w - 8.0f);
        const float cell_w = std::max(16.0f, (grid_avail - 15.0f * gap_x - 3.0f * beat_extra) / 16.0f);
        const float cell_h = 20.0f;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 grid_origin = ImGui::GetCursorScreenPos();

        // Subtle live playhead column highlight behind all 7 lanes
        const float play_x =
            grid_origin.x + label_w +
            static_cast<float>(snap.step_index) * (cell_w + gap_x) +
            static_cast<float>(snap.step_index / 4u) * beat_extra;
        dl->AddRectFilled(
            ImVec2(play_x - 1.5f, grid_origin.y - 2.0f),
            ImVec2(play_x + cell_w + 1.5f, grid_origin.y + 7.0f * (cell_h + 3.0f)),
            ui::to_col32(ui::kAccentAmber.with_alpha(0.18f)), 3.0f);

        for (std::size_t l = 0u; l < kMusicLayerCount; ++l) {
            const auto layer = static_cast<MusicLayer>(l);
            const bool mode_active = is_layer_active_in_intensity(layer, snap.intensity);
            const bool user_muted = (tr.layer_muted[l] != 0u);
            const bool dimmed = user_muted || !mode_active;

            ImGui::PushID(static_cast<int>(500u + l));
            const float row_y = grid_origin.y + static_cast<float>(l) * (cell_h + 3.0f);
            ImGui::SetCursorScreenPos(ImVec2(grid_origin.x, row_y + 2.0f));
            const ui::UiColor lbl_col =
                user_muted ? ui::kTextMuted.with_alpha(0.45f)
                           : (mode_active ? ui::kTextPrimary : ui::kTextMuted);
            ImGui::TextColored(ui::to_imvec4(lbl_col), "%s", kLayerLabels[l]);
            if (ImGui::IsItemHovered() && !mode_active) {
                const char* hint = (layer == MusicLayer::Lead)
                                       ? "Plays in Climax (call-and-response)"
                                       : "Active in higher intensity modes";
                ImGui::SetTooltip("%s", hint);
            }

            for (std::size_t s = 0u; s < kMusicSteps; ++s) {
                const float cx =
                    grid_origin.x + label_w +
                    static_cast<float>(s) * (cell_w + gap_x) +
                    static_cast<float>(s / 4u) * beat_extra;
                ImGui::SetCursorScreenPos(ImVec2(cx, row_y));
                ImGui::PushID(static_cast<int>(s));

                const bool is_playhead = (s == snap.step_index);
                const bool is_beat_start = ((s % 4u) == 0u);
                const bool is_drum = (l < 3u);

                std::string cell_txt{};
                bool filled = false;
                bool accented = false;

                if (is_drum) {
                    uint8_t& val =
                        (l == 0u) ? tr.kick_steps[s]
                                  : ((l == 1u) ? tr.snare_steps[s] : tr.hat_steps[s]);
                    filled = (val > 0u);
                    accented = (val >= 2u);
                    cell_txt = accented ? "X" : (filled ? "o" : "");
                } else {
                    int8_t& deg =
                        (l == 3u) ? tr.bass_steps[s]
                                  : ((l == 4u) ? tr.pluck_steps[s]
                                               : ((l == 5u) ? tr.arp_steps[s] : tr.lead_steps[s]));
                    filled = (deg >= 0);
                    accented = (deg >= 7);
                    cell_txt = format_melodic_cell(tr, layer, deg, snap.bar_index);
                    if (deg < 0) {
                        cell_txt.clear();
                    }
                }

                ui::UiColor bg = is_beat_start ? ui::kBgCardHover : ui::kBgInput;
                if (filled) {
                    bg = accented ? ui::kAccentOrange : ui::kAccentAmber;
                    if (dimmed) {
                        bg = bg.with_alpha(0.32f);
                    }
                } else if (is_playhead) {
                    bg = ui::kAccentAmber.with_alpha(0.22f);
                }

                const ui::UiColor txt_col =
                    filled ? (dimmed ? ui::kTextSecondary : ui::kBgVoid) : ui::kTextMuted;

                ImGui::PushStyleColor(ImGuiCol_Button, ui::to_imvec4(bg));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui::to_imvec4(filled ? ui::kAccentOrange : ui::kBorderStrong));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ui::to_imvec4(ui::kAccentAmber));
                ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(txt_col));

                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    const std::string btn_id = cell_txt + "###cell";
                    if (ImGui::Button(btn_id.c_str(), ImVec2(cell_w, cell_h))) {
                        if (is_drum) {
                            uint8_t& val =
                                (l == 0u) ? tr.kick_steps[s]
                                          : ((l == 1u) ? tr.snare_steps[s] : tr.hat_steps[s]);
                            val = cycle_drum_step(val);
                        } else {
                            int8_t& deg =
                                (l == 3u) ? tr.bass_steps[s]
                                          : ((l == 4u) ? tr.pluck_steps[s]
                                                       : ((l == 5u) ? tr.arp_steps[s] : tr.lead_steps[s]));
                            deg = cycle_melodic_preset(deg, layer);
                        }
                        edited = true;
                    }
                }
                ImGui::PopStyleColor(4);

                if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                    if (is_drum) {
                        uint8_t& val =
                            (l == 0u) ? tr.kick_steps[s]
                                      : ((l == 1u) ? tr.snare_steps[s] : tr.hat_steps[s]);
                        val = 0u;
                    } else {
                        int8_t& deg =
                            (l == 3u) ? tr.bass_steps[s]
                                      : ((l == 4u) ? tr.pluck_steps[s]
                                                   : ((l == 5u) ? tr.arp_steps[s] : tr.lead_steps[s]));
                        deg = kMusicRest;
                    }
                    edited = true;
                }

                if (!is_drum && ImGui::IsItemHovered()) {
                    const float wheel = ImGui::GetIO().MouseWheel;
                    if (wheel != 0.0f) {
                        int8_t& deg =
                            (l == 3u) ? tr.bass_steps[s]
                                      : ((l == 4u) ? tr.pluck_steps[s]
                                                   : ((l == 5u) ? tr.arp_steps[s] : tr.lead_steps[s]));
                        deg = step_melodic_degree(deg, (wheel > 0.0f) ? 1 : -1);
                        edited = true;
                    }
                }

                if (is_playhead) {
                    dl->AddRect(
                        ImVec2(cx, row_y),
                        ImVec2(cx + cell_w, row_y + cell_h),
                        ui::to_col32(ui::kAccentAmber), 3.0f, 0, 1.4f);
                }

                ImGui::PopID();
            }
            ImGui::PopID();
        }
    }
    ImGui::End();

    if (edited) {
        push_track_edit(audio, ui, ed.selected_track);
    }
}

}  // namespace edgecase::app
