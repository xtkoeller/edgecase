#pragma once

#include "net/crypto.hpp"
#include "net/protocol.hpp"
#include "sim/character.hpp"
#include "sim/input.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace edgecase::net {

inline constexpr int32_t kDefaultElo = 1000;
inline constexpr int32_t kMinElo = 100;
inline constexpr int32_t kMaxElo = 9999;
inline constexpr double kEloKFactor = 32.0;
inline constexpr std::size_t kMaxStoredMatches = 500u;

struct AccountRecord {
    uint32_t account_id{0u};
    std::string username{};
    Bytes16 salt{};
    Bytes32 verifier{};
    Bytes32 token_hash{};
    int32_t elo{kDefaultElo};
    uint32_t wins{0u};
    uint32_t losses{0u};
    uint32_t draws{0u};
    uint32_t matches_played{0u};
    std::array<uint32_t, sim::kCharacterCount> char_picks{};

    [[nodiscard]] uint8_t favorite_character() const noexcept;
};

struct MatchHistorySlot {
    uint32_t account_id{0u};
    std::string username{};
    uint8_t character_id{0u};
    uint8_t placement{1u};
    int32_t elo_before{kDefaultElo};
    int16_t elo_delta{0};
    uint8_t remaining_stocks{0u};
};

struct MatchHistoryRecord {
    uint64_t match_seq{0u};
    uint64_t timestamp_unix_s{0u};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t ranked{1u};
    uint8_t player_count{0u};
    uint8_t winner_slot{kDrawWinnerSlot};
    uint32_t final_frame{0u};
    std::array<MatchHistorySlot, sim::kMaxPlayers> slots{};
};

struct MatchRecordSlotInput {
    uint8_t slot_index{0u};
    uint32_t account_id{0u};
    std::string username{};
    uint8_t character_id{0u};
    uint8_t placement{1u};
    uint8_t remaining_stocks{0u};
};

struct MatchRecordInput {
    uint64_t timestamp_unix_s{0u};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t ranked{1u};
    uint8_t player_count{0u};
    uint8_t winner_slot{kDrawWinnerSlot};
    uint32_t final_frame{0u};
    std::array<MatchRecordSlotInput, sim::kMaxPlayers> slots{};
};

struct MatchRatedSlotData {
    uint8_t slot_index{0u};
    uint32_t account_id{0u};
    int32_t elo_before{kDefaultElo};
    int32_t elo_after{kDefaultElo};
    int16_t elo_delta{0};
};

struct MatchRatedBroadcastData {
    uint8_t ranked{0u};
    uint8_t slot_count{0u};
    std::array<MatchRatedSlotData, sim::kMaxPlayers> slots{};
};

struct StoreLeaderboardEntry {
    uint16_t rank{0u};
    uint32_t account_id{0u};
    std::string username{};
    int32_t elo{kDefaultElo};
    uint32_t wins{0u};
    uint32_t losses{0u};
    uint32_t draws{0u};
    uint8_t favorite_char{0u};
};

struct StoreProfileSummary {
    uint32_t account_id{0u};
    std::string username{};
    int32_t elo{kDefaultElo};
    uint32_t rank{0u};
    uint32_t wins{0u};
    uint32_t losses{0u};
    uint32_t draws{0u};
    uint8_t favorite_char{0u};
};

struct StoreRecentMatch {
    uint32_t match_seq{0u};
    uint8_t stage_id{0u};
    uint8_t player_count{0u};
    uint8_t ranked{0u};
    uint8_t placement{1u};
    uint8_t character_id{0u};
    int16_t elo_delta{0};
    std::string winner_name{};
};

[[nodiscard]] std::array<int16_t, sim::kMaxPlayers> compute_pairwise_elo_deltas(
    uint8_t player_count,
    const std::array<int32_t, sim::kMaxPlayers>& ratings,
    const std::array<uint8_t, sim::kMaxPlayers>& placements) noexcept;

class AccountStore {
public:
    bool init(std::string_view data_dir);

    bool register_account(
        std::string_view username,
        const Bytes16& salt,
        const Bytes32& verifier,
        AccountRecord& out_acc,
        Bytes32& out_session_token,
        std::string& out_error);

    [[nodiscard]] const AccountRecord* find_by_username(std::string_view username) const noexcept;
    [[nodiscard]] const AccountRecord* find_by_id(uint32_t account_id) const noexcept;

    bool issue_new_token(uint32_t account_id, Bytes32& out_session_token);
    [[nodiscard]] const AccountRecord* verify_token(
        std::string_view username,
        const Bytes32& token) const noexcept;

    bool record_completed_match(
        const MatchRecordInput& input,
        MatchRatedBroadcastData& out_rated);

    [[nodiscard]] std::vector<StoreLeaderboardEntry> top_leaderboard(
        std::size_t max_entries = 16u) const;

    [[nodiscard]] bool get_profile(
        std::string_view username,
        StoreProfileSummary& out_profile,
        std::vector<StoreRecentMatch>& out_recent,
        std::size_t max_recent = 10u) const;

    [[nodiscard]] std::size_t account_count() const noexcept { return accounts_.size(); }
    [[nodiscard]] std::size_t match_count() const noexcept { return matches_.size(); }

private:
    bool load_accounts();
    bool load_matches();
    bool save_accounts() const;
    bool save_matches() const;

    std::string data_dir_{};
    uint32_t next_account_id_{1u};
    uint64_t next_match_seq_{1u};
    std::vector<AccountRecord> accounts_{};
    std::unordered_map<std::string, std::size_t> name_index_{};
    std::unordered_map<uint32_t, std::size_t> id_index_{};
    std::deque<MatchHistoryRecord> matches_{};
};

}  // namespace edgecase::net
