#pragma once
#include <SQLiteCpp/Database.h>
#include <SQLiteCpp/Statement.h>
#include <dpp/dpp.h>
#include <optional>
#include <string>
#include <vector>

// ── Schema overview ───────────────────────────────────────────────────────────
//
//  guild_settings          (1 global table, 1 row per guild)
//    All per-guild config: prefix, log/welcome channels, captcha config,
//    and a feature-enable flag for every command folder.
//
//  mod_cases_<guild_id>    (1 table per guild, created on demand)
//    Created when moderation is enabled for that guild.
//    Contains that guild's moderation case log only.
//
//  user_settings           intentionally omitted — not yet needed.
//
// ─────────────────────────────────────────────────────────────────────────────

// ── Lifecycle ─────────────────────────────────────────────────────────────────
SQLite::Database init_database();
void             create_tables(SQLite::Database& db);

// ── Guild row ─────────────────────────────────────────────────────────────────

struct GuildSettings {
    dpp::snowflake guild_id{0};

    // General
    std::string    prefix{"!"};
    dpp::snowflake log_channel{0};
    dpp::snowflake welcome_channel{0};

    // Feature flags (maps 1:1 to command folders)
    bool feat_captcha    {false};
    bool feat_chat       {false};
    bool feat_github     {false};
    bool feat_moderation {false};
    bool feat_phone      {false};
    bool feat_automod    {false};

    // Log flags bitmask (stored as a single INTEGER column)
    // Use LOG_FLAG_* constants to test/set individual bits.
    int  log_flags{0};

    // Captcha config (used when feat_captcha = true)
    dpp::snowflake captcha_channel{0};
    dpp::snowflake captcha_role{0};
    dpp::snowflake captcha_message{0};
};

// Register a guild (INSERT OR IGNORE). Returns true if newly inserted.
bool init_guild(dpp::snowflake guild_id, SQLite::Database& db);

// Remove a guild row and drop its per-guild mod table if it exists.
void delete_guild(dpp::snowflake guild_id, SQLite::Database& db);

// Fetch all settings for a guild. Returns nullopt if the guild row doesn't exist.
std::optional<GuildSettings> get_guild_settings(dpp::snowflake guild_id,
                                                  SQLite::Database& db);

// ── Feature flags ─────────────────────────────────────────────────────────────

// Enable or disable a feature for a guild.
// feature must be one of: "captcha", "chat", "github", "moderation", "phone", "automod"
void set_feature(dpp::snowflake guild_id, const std::string& feature,
                 bool enabled, SQLite::Database& db);

bool get_feature(dpp::snowflake guild_id, const std::string& feature,
                 SQLite::Database& db);

// ── Log flags ─────────────────────────────────────────────────────────────────
// A single INTEGER column (log_flags) stores 3 sub-flags via bit manipulation.

constexpr int LOG_FLAG_MODLOGS   = 1 << 0; // bit 0 — moderation action logs
constexpr int LOG_FLAG_CHATLOGS  = 1 << 1; // bit 1 — chat / message logs
constexpr int LOG_FLAG_OTHERLOGS = 1 << 2; // bit 2 — other / miscellaneous logs

// Set or clear one flag bit. flag_bit must be one of the LOG_FLAG_* constants.
void set_log_flag(dpp::snowflake guild_id, int flag_bit, bool enabled,
                  SQLite::Database& db);

// Return the raw log_flags integer for a guild (0 if row not found).
int get_log_flags(dpp::snowflake guild_id, SQLite::Database& db);

// Convenience: test whether a specific flag is set in a raw log_flags value.
inline bool has_log_flag(int log_flags, int flag_bit) {
    return (log_flags & flag_bit) != 0;
}

// ── Captcha config ────────────────────────────────────────────────────────────
// Stored as columns on the guild_settings row (no separate table).

void set_captcha_config(dpp::snowflake guild_id, dpp::snowflake channel_id,
                        dpp::snowflake role_id,   dpp::snowflake message_id,
                        SQLite::Database& db);

struct CaptchaConfig {
    dpp::snowflake channel_id{0};
    dpp::snowflake role_id{0};
    dpp::snowflake message_id{0};
};

// Returns CaptchaConfig. All snowflakes are 0 if the guild has no captcha config.
CaptchaConfig get_captcha_config(dpp::snowflake guild_id, SQLite::Database& db);

// ── Per-guild moderation cases ────────────────────────────────────────────────
// Each guild that has moderation enabled gets its own table: mod_cases_<guild_id>
// This means queries never touch another guild's data.

struct ModerationCase {
    int64_t        case_id{0};
    std::string    action;       // "ban", "kick", "mute", "warn", "role"
    dpp::snowflake target_id{0};
    dpp::snowflake mod_id{0};
    std::string    reason;
    std::string    extra;        // optional metadata (e.g. duration)
    std::string    created_at;   // SQLite CURRENT_TIMESTAMP string
};

// Create the per-guild mod table (idempotent). Call when moderation is enabled.
void enable_mod_cases(dpp::snowflake guild_id, SQLite::Database& db);

// Drop the per-guild mod table. Call when moderation is disabled or the guild leaves.
void disable_mod_cases(dpp::snowflake guild_id, SQLite::Database& db);

// Insert a new case; returns the assigned case_id, or -1 on failure.
int64_t add_mod_case(dpp::snowflake guild_id, const std::string& action,
                     dpp::snowflake target_id, dpp::snowflake mod_id,
                     const std::string& reason, const std::string& extra,
                     SQLite::Database& db);

// Retrieve one case by case_id. Returns nullopt if not found.
std::optional<ModerationCase> get_mod_case(dpp::snowflake guild_id, int64_t case_id,
                                            SQLite::Database& db);

// Retrieve all cases for a guild, newest first.
// Pass target_id = 0 to get all cases; non-zero filters by that user.
std::vector<ModerationCase> get_guild_mod_cases(dpp::snowflake guild_id,
                                                 SQLite::Database& db,
                                                 dpp::snowflake target_id = 0);

// Delete a specific case. Returns true if a row was removed.
bool delete_mod_case(dpp::snowflake guild_id, int64_t case_id, SQLite::Database& db);