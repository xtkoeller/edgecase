#include "net/account_store.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace edgecase::net {

namespace {

constexpr std::string_view kAccountsHeader = "#EDGECASE_ACCOUNTS_V1";
constexpr std::string_view kMatchesHeader = "#EDGECASE_MATCHES_V1";

[[nodiscard]] bool is_all_zero_32(const Bytes32& b) noexcept {
    uint8_t acc = 0u;
    for (uint8_t v : b) {
        acc |= v;
    }
    return acc == 0u;
}

[[nodiscard]] std::string sanitize_tsv_field(std::string_view s, std::size_t max_len = kMaxPlayerNameLen) {
    std::string out;
    out.reserve(std::min(s.size(), max_len));
    for (char c : s) {
        if (out.size() >= max_len) {
            break;
        }
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc >= 32u && uc < 127u && c != '\t') {
            out.push_back(c);
        }
    }
    if (out.empty()) {
        out = "Player";
    }
    return out;
}

[[nodiscard]] std::vector<std::string_view> split_tsv(std::string_view line) {
    std::vector<std::string_view> cols;
    std::size_t start = 0u;
    while (start <= line.size()) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            cols.push_back(line.substr(start));
            break;
        }
        cols.push_back(line.substr(start, tab - start));
        start = tab + 1u;
    }
    return cols;
}

[[nodiscard]] bool parse_u32(std::string_view sv, uint32_t& out) noexcept {
    if (sv.empty()) return false;
    uint64_t val = 0u;
    for (char c : sv) {
        if (c < '0' || c > '9') return false;
        val = val * 10u + static_cast<uint64_t>(c - '0');
        if (val > 0xFFFFFFFFULL) return false;
    }
    out = static_cast<uint32_t>(val);
    return true;
}

[[nodiscard]] bool parse_u64(std::string_view sv, uint64_t& out) noexcept {
    if (sv.empty()) return false;
    uint64_t val = 0u;
    for (char c : sv) {
        if (c < '0' || c > '9') return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (val > (UINT64_MAX - digit) / 10u) return false;
        val = val * 10u + digit;
    }
    out = val;
    return true;
}

[[nodiscard]] bool parse_i32(std::string_view sv, int32_t& out) noexcept {
    if (sv.empty()) return false;
    bool neg = false;
    std::size_t idx = 0u;
    if (sv[0] == '-') {
        neg = true;
        idx = 1u;
    } else if (sv[0] == '+') {
        idx = 1u;
    }
    if (idx >= sv.size()) return false;
    int64_t val = 0;
    for (; idx < sv.size(); ++idx) {
        const char c = sv[idx];
        if (c < '0' || c > '9') return false;
        val = val * 10 + static_cast<int64_t>(c - '0');
        if (val > 0x7FFFFFFFLL + (neg ? 1LL : 0LL)) return false;
    }
    out = static_cast<int32_t>(neg ? -val : val);
    return true;
}

[[nodiscard]] bool atomic_write_file(const std::filesystem::path& path, const std::string& content) {
    const std::filesystem::path tmp = path.string() + ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) {
            return false;
        }
    }
#if defined(_WIN32)
    const std::wstring wtmp = tmp.wstring();
    const std::wstring wdst = path.wstring();
    if (MoveFileExW(wtmp.c_str(), wdst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        std::error_code ec{};
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
#else
    std::error_code ec{};
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
#endif
}

[[nodiscard]] bool account_ranks_before(const AccountRecord& a, const AccountRecord& b) noexcept {
    if (a.elo != b.elo) return a.elo > b.elo;
    if (a.wins != b.wins) return a.wins > b.wins;
    return a.account_id < b.account_id;
}

}  // namespace

uint8_t AccountRecord::favorite_character() const noexcept {
    uint8_t best = 0u;
    uint32_t best_count = 0u;
    for (std::size_t i = 0; i < sim::kCharacterCount; ++i) {
        if (char_picks[i] > best_count) {
            best_count = char_picks[i];
            best = static_cast<uint8_t>(i);
        }
    }
    return best;
}

std::array<int16_t, sim::kMaxPlayers> compute_pairwise_elo_deltas(
    uint8_t player_count,
    const std::array<int32_t, sim::kMaxPlayers>& ratings,
    const std::array<uint8_t, sim::kMaxPlayers>& placements) noexcept {
    std::array<int16_t, sim::kMaxPlayers> deltas{};
    if (player_count < 2u || player_count > sim::kMaxPlayers) {
        return deltas;
    }
    const double k_scaled = kEloKFactor / static_cast<double>(player_count - 1u);
    for (uint8_t i = 0u; i < player_count; ++i) {
        double sum = 0.0;
        for (uint8_t j = 0u; j < player_count; ++j) {
            if (i == j) {
                continue;
            }
            const double diff = static_cast<double>(ratings[j] - ratings[i]);
            const double expected = 1.0 / (1.0 + std::pow(10.0, diff / 400.0));
            double actual = 0.5;
            if (placements[i] < placements[j]) {
                actual = 1.0;
            } else if (placements[i] > placements[j]) {
                actual = 0.0;
            }
            sum += (actual - expected);
        }
        deltas[i] = static_cast<int16_t>(std::lround(k_scaled * sum));
    }
    return deltas;
}

bool AccountStore::init(std::string_view data_dir) {
    data_dir_.assign(data_dir);
    next_account_id_ = 1u;
    next_match_seq_ = 1u;
    accounts_.clear();
    name_index_.clear();
    id_index_.clear();
    matches_.clear();

    if (data_dir_.empty()) {
        return true;
    }

    std::error_code ec{};
    std::filesystem::create_directories(std::filesystem::path(data_dir_), ec);
    if (ec) {
        return false;
    }

    if (!load_accounts()) {
        return false;
    }
    if (!load_matches()) {
        return false;
    }
    return true;
}

bool AccountStore::register_account(
    std::string_view username,
    const Bytes16& salt,
    const Bytes32& verifier,
    AccountRecord& out_acc,
    Bytes32& out_session_token,
    std::string& out_error) {
    out_error.clear();
    if (!is_valid_username(username)) {
        out_error = "Username must be 3-20 chars (A-Z, 0-9, _, -)";
        return false;
    }
    const std::string lower = lowercase_ascii(username);
    if (name_index_.find(lower) != name_index_.end()) {
        out_error = "Username is already taken";
        return false;
    }

    Bytes32 token{};
    if (!random_bytes(token.data(), token.size())) {
        out_error = "Failed to generate session token";
        return false;
    }

    AccountRecord rec{};
    rec.account_id = next_account_id_++;
    rec.username.assign(username);
    rec.salt = salt;
    rec.verifier = verifier;
    rec.token_hash = sha256(token.data(), token.size());
    rec.elo = kDefaultElo;

    const std::size_t idx = accounts_.size();
    accounts_.push_back(rec);
    name_index_[lower] = idx;
    id_index_[rec.account_id] = idx;

    if (!data_dir_.empty() && !save_accounts()) {
        // Roll back in-memory insertion on disk error
        id_index_.erase(rec.account_id);
        name_index_.erase(lower);
        accounts_.pop_back();
        out_error = "Failed to persist account";
        return false;
    }

    out_acc = rec;
    out_session_token = token;
    return true;
}

const AccountRecord* AccountStore::find_by_username(std::string_view username) const noexcept {
    if (username.empty()) {
        return nullptr;
    }
    const std::string lower = lowercase_ascii(username);
    const auto it = name_index_.find(lower);
    if (it == name_index_.end()) {
        return nullptr;
    }
    return &accounts_[it->second];
}

const AccountRecord* AccountStore::find_by_id(uint32_t account_id) const noexcept {
    if (account_id == 0u) {
        return nullptr;
    }
    const auto it = id_index_.find(account_id);
    if (it == id_index_.end()) {
        return nullptr;
    }
    return &accounts_[it->second];
}

bool AccountStore::issue_new_token(uint32_t account_id, Bytes32& out_session_token) {
    const auto it = id_index_.find(account_id);
    if (it == id_index_.end()) {
        return false;
    }
    Bytes32 token{};
    if (!random_bytes(token.data(), token.size())) {
        return false;
    }
    const Bytes32 old_hash = accounts_[it->second].token_hash;
    accounts_[it->second].token_hash = sha256(token.data(), token.size());
    if (!data_dir_.empty() && !save_accounts()) {
        accounts_[it->second].token_hash = old_hash;
        return false;
    }
    out_session_token = token;
    return true;
}

const AccountRecord* AccountStore::verify_token(
    std::string_view username,
    const Bytes32& token) const noexcept {
    const AccountRecord* acc = find_by_username(username);
    if (acc == nullptr || is_all_zero_32(acc->token_hash)) {
        return nullptr;
    }
    const Bytes32 got_hash = sha256(token.data(), token.size());
    if (!ct_equal_32(got_hash, acc->token_hash)) {
        return nullptr;
    }
    return acc;
}

bool AccountStore::record_completed_match(
    const MatchRecordInput& input,
    MatchRatedBroadcastData& out_rated) {
    out_rated = MatchRatedBroadcastData{};
    if (input.player_count < 2u || input.player_count > sim::kMaxPlayers) {
        return false;
    }

    const uint8_t n = input.player_count;
    bool effective_ranked = (input.ranked != 0u);
    std::array<AccountRecord*, sim::kMaxPlayers> accs{};
    std::array<AccountRecord, sim::kMaxPlayers> saved_accounts{};
    std::array<bool, sim::kMaxPlayers> has_saved{};

    for (uint8_t i = 0u; i < n; ++i) {
        const uint32_t aid = input.slots[i].account_id;
        if (aid != 0u) {
            const auto it = id_index_.find(aid);
            if (it != id_index_.end()) {
                accs[i] = &accounts_[it->second];
                saved_accounts[i] = *accs[i];
                has_saved[i] = true;
            }
        }
    }

    if (effective_ranked) {
        for (uint8_t i = 0u; i < n; ++i) {
            if (accs[i] == nullptr) {
                effective_ranked = false;
                break;
            }
            for (uint8_t j = static_cast<uint8_t>(i + 1u); j < n; ++j) {
                if (accs[j] != nullptr && accs[i]->account_id == accs[j]->account_id) {
                    effective_ranked = false;
                    break;
                }
            }
            if (!effective_ranked) {
                break;
            }
        }
    }

    const uint64_t saved_next_match_seq = next_match_seq_;
    MatchHistoryRecord rec{};
    rec.match_seq = next_match_seq_++;
    rec.timestamp_unix_s = input.timestamp_unix_s;
    rec.stage_id = input.stage_id;
    rec.stocks = input.stocks;
    rec.ranked = effective_ranked ? 1u : 0u;
    rec.player_count = n;
    rec.winner_slot = input.winner_slot;
    rec.final_frame = input.final_frame;

    out_rated.ranked = rec.ranked;
    out_rated.slot_count = n;

    if (effective_ranked) {
        std::array<int32_t, sim::kMaxPlayers> ratings{};
        std::array<uint8_t, sim::kMaxPlayers> placements{};
        uint8_t first_place_count = 0u;
        for (uint8_t i = 0u; i < n; ++i) {
            ratings[i] = accs[i]->elo;
            placements[i] = input.slots[i].placement;
            if (placements[i] == 1u) {
                ++first_place_count;
            }
        }
        const auto raw_deltas = compute_pairwise_elo_deltas(n, ratings, placements);

        for (uint8_t i = 0u; i < n; ++i) {
            AccountRecord* acc = accs[i];
            const int32_t before = acc->elo;
            const int32_t after = std::clamp(
                before + static_cast<int32_t>(raw_deltas[i]),
                kMinElo,
                kMaxElo);
            const int16_t applied = static_cast<int16_t>(after - before);

            acc->elo = after;
            acc->matches_played += 1u;
            if (first_place_count == 1u) {
                if (placements[i] == 1u) {
                    acc->wins += 1u;
                } else {
                    acc->losses += 1u;
                }
            } else if (first_place_count >= 2u) {
                if (placements[i] == 1u) {
                    acc->draws += 1u;
                } else {
                    acc->losses += 1u;
                }
            } else {
                acc->draws += 1u;
            }
            if (input.slots[i].character_id < sim::kCharacterCount) {
                acc->char_picks[input.slots[i].character_id] += 1u;
            }

            MatchHistorySlot hs{};
            hs.account_id = acc->account_id;
            hs.username = acc->username;
            hs.character_id = input.slots[i].character_id;
            hs.placement = placements[i];
            hs.elo_before = before;
            hs.elo_delta = applied;
            hs.remaining_stocks = input.slots[i].remaining_stocks;
            rec.slots[i] = hs;

            MatchRatedSlotData rs{};
            rs.slot_index = input.slots[i].slot_index;
            rs.account_id = acc->account_id;
            rs.elo_before = before;
            rs.elo_after = after;
            rs.elo_delta = applied;
            out_rated.slots[i] = rs;
        }
    } else {
        for (uint8_t i = 0u; i < n; ++i) {
            AccountRecord* acc = accs[i];
            if (acc != nullptr && input.slots[i].character_id < sim::kCharacterCount) {
                acc->char_picks[input.slots[i].character_id] += 1u;
            }
            const int32_t elo_now = (acc != nullptr) ? acc->elo : kDefaultElo;

            MatchHistorySlot hs{};
            hs.account_id = (acc != nullptr) ? acc->account_id : 0u;
            hs.username = (acc != nullptr) ? acc->username : sanitize_tsv_field(input.slots[i].username);
            hs.character_id = input.slots[i].character_id;
            hs.placement = input.slots[i].placement;
            hs.elo_before = elo_now;
            hs.elo_delta = 0;
            hs.remaining_stocks = input.slots[i].remaining_stocks;
            rec.slots[i] = hs;

            MatchRatedSlotData rs{};
            rs.slot_index = input.slots[i].slot_index;
            rs.account_id = hs.account_id;
            rs.elo_before = elo_now;
            rs.elo_after = elo_now;
            rs.elo_delta = 0;
            out_rated.slots[i] = rs;
        }
    }

    bool evicted_oldest = false;
    MatchHistoryRecord saved_oldest{};
    if (matches_.size() >= kMaxStoredMatches) {
        saved_oldest = matches_.front();
        matches_.pop_front();
        evicted_oldest = true;
    }
    matches_.push_back(std::move(rec));

    if (!data_dir_.empty()) {
        const bool ok_a = save_accounts();
        const bool ok_m = ok_a ? save_matches() : false;
        if (!ok_a || !ok_m) {
            // Roll back all in-memory mutations (and revert accounts.tsv if save_matches failed)
            matches_.pop_back();
            if (evicted_oldest) {
                matches_.push_front(std::move(saved_oldest));
            }
            next_match_seq_ = saved_next_match_seq;
            for (uint8_t i = 0u; i < n; ++i) {
                if (has_saved[i] && accs[i] != nullptr) {
                    *accs[i] = saved_accounts[i];
                }
            }
            if (ok_a && !ok_m) {
                (void)save_accounts();
            }
            out_rated = MatchRatedBroadcastData{};
            return false;
        }
    }
    return true;
}

std::vector<StoreLeaderboardEntry> AccountStore::top_leaderboard(std::size_t max_entries) const {
    std::vector<std::size_t> order(accounts_.size());
    std::iota(order.begin(), order.end(), std::size_t{0u});
    std::sort(order.begin(), order.end(), [&](std::size_t ia, std::size_t ib) {
        return account_ranks_before(accounts_[ia], accounts_[ib]);
    });

    const std::size_t count = std::min(order.size(), max_entries);
    std::vector<StoreLeaderboardEntry> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const AccountRecord& a = accounts_[order[i]];
        StoreLeaderboardEntry e{};
        e.rank = static_cast<uint16_t>(i + 1u);
        e.account_id = a.account_id;
        e.username = a.username;
        e.elo = a.elo;
        e.wins = a.wins;
        e.losses = a.losses;
        e.draws = a.draws;
        e.favorite_char = a.favorite_character();
        out.push_back(std::move(e));
    }
    return out;
}

bool AccountStore::get_profile(
    std::string_view username,
    StoreProfileSummary& out_profile,
    std::vector<StoreRecentMatch>& out_recent,
    std::size_t max_recent) const {
    out_profile = StoreProfileSummary{};
    out_recent.clear();

    const AccountRecord* acc = find_by_username(username);
    if (acc == nullptr) {
        return false;
    }

    uint32_t rank = 1u;
    for (const AccountRecord& other : accounts_) {
        if (other.account_id != acc->account_id && account_ranks_before(other, *acc)) {
            ++rank;
        }
    }

    out_profile.account_id = acc->account_id;
    out_profile.username = acc->username;
    out_profile.elo = acc->elo;
    out_profile.rank = rank;
    out_profile.wins = acc->wins;
    out_profile.losses = acc->losses;
    out_profile.draws = acc->draws;
    out_profile.favorite_char = acc->favorite_character();

    for (auto it = matches_.rbegin(); it != matches_.rend() && out_recent.size() < max_recent; ++it) {
        const MatchHistoryRecord& m = *it;
        for (uint8_t i = 0u; i < m.player_count && i < sim::kMaxPlayers; ++i) {
            if (m.slots[i].account_id == acc->account_id) {
                StoreRecentMatch rm{};
                rm.match_seq = static_cast<uint32_t>(m.match_seq);
                rm.stage_id = m.stage_id;
                rm.player_count = m.player_count;
                rm.ranked = m.ranked;
                rm.placement = m.slots[i].placement;
                rm.character_id = m.slots[i].character_id;
                rm.elo_delta = m.slots[i].elo_delta;
                if (m.winner_slot == kDrawWinnerSlot || m.winner_slot >= m.player_count) {
                    rm.winner_name = "Draw";
                } else {
                    rm.winner_name = m.slots[m.winner_slot].username;
                }
                out_recent.push_back(std::move(rm));
                break;
            }
        }
    }
    return true;
}

bool AccountStore::load_accounts() {
    const std::filesystem::path path = std::filesystem::path(data_dir_) / "accounts.tsv";
    std::error_code ec{};
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }

    std::string line;
    bool first_line = true;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (first_line) {
            first_line = false;
            if (line == kAccountsHeader) {
                continue;
            }
        }
        if (line[0] == '#') {
            continue;
        }

        const auto cols = split_tsv(line);
        constexpr std::size_t kLegacyMinCharCols = 8u;
        if (cols.size() < 10u + kLegacyMinCharCols) {
            continue;
        }
        AccountRecord rec{};
        if (!parse_u32(cols[0], rec.account_id) || rec.account_id == 0u) continue;
        if (!is_valid_username(cols[1])) continue;
        rec.username.assign(cols[1]);
        if (!from_hex(cols[2], rec.salt.data(), rec.salt.size())) continue;
        if (!from_hex(cols[3], rec.verifier.data(), rec.verifier.size())) continue;
        if (!from_hex(cols[4], rec.token_hash.data(), rec.token_hash.size())) continue;
        if (!parse_i32(cols[5], rec.elo)) continue;
        rec.elo = std::clamp(rec.elo, kMinElo, kMaxElo);
        if (!parse_u32(cols[6], rec.wins)) continue;
        if (!parse_u32(cols[7], rec.losses)) continue;
        if (!parse_u32(cols[8], rec.draws)) continue;
        if (!parse_u32(cols[9], rec.matches_played)) continue;
        bool picks_ok = true;
        const std::size_t raw_pick_cols = cols.size() - 10u;
        if (raw_pick_cols == 12u) {
            // Legacy pre-v0.7.0 12-slot row: preserve 0..5, insert Esper=0 (6), Civic=0 (7), Fluxo=0 (8), shift 6..11 -> 9..14.
            for (std::size_t c = 0; c < 6u; ++c) {
                if (!parse_u32(cols[10u + c], rec.char_picks[c])) {
                    picks_ok = false;
                    break;
                }
            }
            rec.char_picks[6u] = 0u;
            rec.char_picks[7u] = 0u;
            rec.char_picks[8u] = 0u;
            if (picks_ok) {
                for (std::size_t c = 6u; c < 12u; ++c) {
                    if (!parse_u32(cols[10u + c], rec.char_picks[c + 3u])) {
                        picks_ok = false;
                        break;
                    }
                }
            }
        } else if (raw_pick_cols == 13u) {
            // v0.7.x 13-slot row: preserve 0..6, insert Civic=0 (7), Fluxo=0 (8), shift 7..12 -> 9..14.
            for (std::size_t c = 0; c < 7u; ++c) {
                if (!parse_u32(cols[10u + c], rec.char_picks[c])) {
                    picks_ok = false;
                    break;
                }
            }
            rec.char_picks[7u] = 0u;
            rec.char_picks[8u] = 0u;
            if (picks_ok) {
                for (std::size_t c = 7u; c < 13u; ++c) {
                    if (!parse_u32(cols[10u + c], rec.char_picks[c + 2u])) {
                        picks_ok = false;
                        break;
                    }
                }
            }
        } else if (raw_pick_cols == 14u) {
            // v0.8.0 14-slot row: preserve 0..7, insert Fluxo=0 (8), shift 8..13 -> 9..14.
            for (std::size_t c = 0; c < 8u; ++c) {
                if (!parse_u32(cols[10u + c], rec.char_picks[c])) {
                    picks_ok = false;
                    break;
                }
            }
            rec.char_picks[8u] = 0u;
            if (picks_ok) {
                for (std::size_t c = 8u; c < 14u; ++c) {
                    if (!parse_u32(cols[10u + c], rec.char_picks[c + 1u])) {
                        picks_ok = false;
                        break;
                    }
                }
            }
        } else {
            const std::size_t pick_cols = std::min<std::size_t>(sim::kCharacterCount, raw_pick_cols);
            for (std::size_t c = 0; c < pick_cols; ++c) {
                if (!parse_u32(cols[10u + c], rec.char_picks[c])) {
                    picks_ok = false;
                    break;
                }
            }
        }
        if (!picks_ok) continue;

        const std::string lower = lowercase_ascii(rec.username);
        if (name_index_.find(lower) != name_index_.end() || id_index_.find(rec.account_id) != id_index_.end()) {
            continue;
        }
        const std::size_t idx = accounts_.size();
        accounts_.push_back(std::move(rec));
        name_index_[lower] = idx;
        id_index_[accounts_[idx].account_id] = idx;
        next_account_id_ = std::max(next_account_id_, accounts_[idx].account_id + 1u);
    }
    return true;
}

bool AccountStore::load_matches() {
    const std::filesystem::path path = std::filesystem::path(data_dir_) / "matches.tsv";
    std::error_code ec{};
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return false;
    }

    std::string line;
    bool first_line = true;
    int schema_ver = 1;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (first_line) {
            first_line = false;
            if (line == kMatchesHeader) {
                continue;
            }
            if (line.find("#schema=4") != std::string::npos) {
                schema_ver = 4;
                continue;
            }
            if (line.find("#schema=3") != std::string::npos) {
                schema_ver = 3;
                continue;
            }
            if (line.find("#schema=2") != std::string::npos) {
                schema_ver = 2;
                continue;
            }
        }
        if (line[0] == '#') {
            if (line.find("#schema=4") != std::string::npos) {
                schema_ver = 4;
            } else if (line.find("#schema=3") != std::string::npos) {
                schema_ver = 3;
            } else if (line.find("#schema=2") != std::string::npos) {
                schema_ver = 2;
            }
            continue;
        }

        const auto cols = split_tsv(line);
        if (cols.size() < 8u) {
            continue;
        }
        MatchHistoryRecord m{};
        uint32_t stage_u32 = 0u;
        uint32_t stocks_u32 = 0u;
        uint32_t ranked_u32 = 0u;
        uint32_t pcount_u32 = 0u;
        uint32_t winner_u32 = 0u;
        if (!parse_u64(cols[0], m.match_seq)) continue;
        if (!parse_u64(cols[1], m.timestamp_unix_s)) continue;
        if (!parse_u32(cols[2], stage_u32)) continue;
        if (!parse_u32(cols[3], stocks_u32)) continue;
        if (!parse_u32(cols[4], ranked_u32)) continue;
        if (!parse_u32(cols[5], pcount_u32)) continue;
        if (!parse_u32(cols[6], winner_u32)) continue;
        if (!parse_u32(cols[7], m.final_frame)) continue;
        if (pcount_u32 < 2u || pcount_u32 > sim::kMaxPlayers) continue;
        if (cols.size() < 8u + static_cast<std::size_t>(pcount_u32) * 7u) continue;

        m.stage_id = static_cast<uint8_t>(stage_u32);
        m.stocks = static_cast<uint8_t>(stocks_u32);
        m.ranked = ranked_u32 != 0u ? 1u : 0u;
        m.player_count = static_cast<uint8_t>(pcount_u32);
        m.winner_slot = static_cast<uint8_t>(winner_u32);

        bool slots_ok = true;
        for (uint8_t i = 0u; i < m.player_count; ++i) {
            const std::size_t base = 8u + static_cast<std::size_t>(i) * 7u;
            uint32_t cid = 0u;
            uint32_t place = 0u;
            int32_t delta_i32 = 0;
            uint32_t rem_s = 0u;
            if (!parse_u32(cols[base + 0u], m.slots[i].account_id)) { slots_ok = false; break; }
            m.slots[i].username = sanitize_tsv_field(cols[base + 1u]);
            if (!parse_u32(cols[base + 2u], cid)) { slots_ok = false; break; }
            if (!parse_u32(cols[base + 3u], place)) { slots_ok = false; break; }
            if (!parse_i32(cols[base + 4u], m.slots[i].elo_before)) { slots_ok = false; break; }
            if (!parse_i32(cols[base + 5u], delta_i32)) { slots_ok = false; break; }
            if (!parse_u32(cols[base + 6u], rem_s)) { slots_ok = false; break; }
            if (schema_ver == 1 && cid >= 6u && cid + 3u < sim::kCharacterCount) {
                cid += 3u;
            } else if (schema_ver == 2 && cid >= 7u && cid + 2u < sim::kCharacterCount) {
                cid += 2u;
            } else if (schema_ver == 3 && cid >= 8u && cid + 1u < sim::kCharacterCount) {
                cid += 1u;
            }
            m.slots[i].character_id = static_cast<uint8_t>(cid);
            m.slots[i].placement = static_cast<uint8_t>(place);
            m.slots[i].elo_delta = static_cast<int16_t>(delta_i32);
            m.slots[i].remaining_stocks = static_cast<uint8_t>(rem_s);
        }
        if (!slots_ok) continue;

        next_match_seq_ = std::max(next_match_seq_, m.match_seq + 1u);
        matches_.push_back(std::move(m));
        while (matches_.size() > kMaxStoredMatches) {
            matches_.pop_front();
        }
    }
    return true;
}

bool AccountStore::save_accounts() const {
    std::ostringstream oss;
    oss << kAccountsHeader << '\n';
    for (const AccountRecord& a : accounts_) {
        oss << a.account_id << '\t'
            << a.username << '\t'
            << to_hex(a.salt.data(), a.salt.size()) << '\t'
            << to_hex(a.verifier.data(), a.verifier.size()) << '\t'
            << to_hex(a.token_hash.data(), a.token_hash.size()) << '\t'
            << a.elo << '\t'
            << a.wins << '\t'
            << a.losses << '\t'
            << a.draws << '\t'
            << a.matches_played;
        for (std::size_t c = 0; c < sim::kCharacterCount; ++c) {
            oss << '\t' << a.char_picks[c];
        }
        oss << '\n';
    }
    return atomic_write_file(std::filesystem::path(data_dir_) / "accounts.tsv", oss.str());
}

bool AccountStore::save_matches() const {
    std::ostringstream oss;
    oss << kMatchesHeader << '\n' << "#schema=4\n";
    for (const MatchHistoryRecord& m : matches_) {
        oss << m.match_seq << '\t'
            << m.timestamp_unix_s << '\t'
            << static_cast<uint32_t>(m.stage_id) << '\t'
            << static_cast<uint32_t>(m.stocks) << '\t'
            << static_cast<uint32_t>(m.ranked) << '\t'
            << static_cast<uint32_t>(m.player_count) << '\t'
            << static_cast<uint32_t>(m.winner_slot) << '\t'
            << m.final_frame;
        for (uint8_t i = 0u; i < m.player_count && i < sim::kMaxPlayers; ++i) {
            const MatchHistorySlot& s = m.slots[i];
            oss << '\t' << s.account_id
                << '\t' << sanitize_tsv_field(s.username)
                << '\t' << static_cast<uint32_t>(s.character_id)
                << '\t' << static_cast<uint32_t>(s.placement)
                << '\t' << s.elo_before
                << '\t' << static_cast<int32_t>(s.elo_delta)
                << '\t' << static_cast<uint32_t>(s.remaining_stocks);
        }
        oss << '\n';
    }
    return atomic_write_file(std::filesystem::path(data_dir_) / "matches.tsv", oss.str());
}

}  // namespace edgecase::net
