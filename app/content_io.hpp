#pragma once

#include "sim/anim_bank.hpp"
#include "sim/character.hpp"
#include "sim/moves.hpp"
#include "sim/rules.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"

#include <array>
#include <string>
#include <vector>

namespace edgecase::app {

struct ContentMetadata {
    std::array<std::string, sim::kCharacterCount> character_names{};
    std::array<std::string, sim::kStageCount> stage_names{};

    [[nodiscard]] static ContentMetadata defaults();
};

[[nodiscard]] const char* bone_id_name(sim::BoneId bone) noexcept;
[[nodiscard]] const char* anim_style_name(sim::AnimStyle style) noexcept;
[[nodiscard]] const char* move_boost_mode_name(sim::MoveBoostMode mode) noexcept;
[[nodiscard]] const char* special_behavior_name(sim::SpecialBehavior behavior) noexcept;
[[nodiscard]] const char* move_id_key_name(sim::MoveId id) noexcept;
[[nodiscard]] const char* editable_anim_state_name(sim::EditableAnimState state) noexcept;

[[nodiscard]] std::string sanitize_content_slug(const std::string& name);

[[nodiscard]] std::string serialize_stage_json(
    const std::string& name,
    const sim::StageDef& stage,
    int preferred_slot = -1);

[[nodiscard]] bool deserialize_stage_json(
    const std::string& json_text,
    std::string& out_name,
    sim::StageDef& out_stage,
    int& out_preferred_slot);

[[nodiscard]] std::string serialize_character_json(
    const std::string& name,
    const sim::CharacterDef& ch,
    int preferred_slot = -1,
    const sim::CharacterAnimOverrides* anims = nullptr);

[[nodiscard]] bool deserialize_character_json(
    const std::string& json_text,
    std::string& out_name,
    sim::CharacterDef& out_ch,
    int& out_preferred_slot,
    sim::CharacterAnimOverrides* out_anims = nullptr);

[[nodiscard]] bool save_stage_file(
    const std::string& dir,
    const std::string& name,
    const sim::StageDef& stage,
    int preferred_slot = -1,
    std::string* out_path = nullptr);

[[nodiscard]] bool load_stage_file(
    const std::string& path,
    std::string& out_name,
    sim::StageDef& out_stage,
    int& out_preferred_slot);

[[nodiscard]] bool save_character_file(
    const std::string& dir,
    const std::string& name,
    const sim::CharacterDef& ch,
    int preferred_slot = -1,
    std::string* out_path = nullptr,
    const sim::CharacterAnimOverrides* anims = nullptr);

[[nodiscard]] bool load_character_file(
    const std::string& path,
    std::string& out_name,
    sim::CharacterDef& out_ch,
    int& out_preferred_slot,
    sim::CharacterAnimOverrides* out_anims = nullptr);

[[nodiscard]] std::vector<std::string> list_json_files(const std::string& dir);

void autoload_custom_content(
    const std::string& data_root,
    sim::SimRules& rules,
    ContentMetadata& meta,
    sim::AnimBank* anim_bank = nullptr);

[[nodiscard]] std::string format_anim_clip_cpp(
    const std::string& label,
    const sim::AnimClip& clip);

}  // namespace edgecase::app
