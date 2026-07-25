#pragma once
#include <dpp/dpp.h>
#include <dpp/json.h>
#include <optional>
#include <string>
#include <vector>

// Database wrapper for rqlite HTTP cluster API
struct Database {
    std::string url;

    // Execute an SQL statement (INSERT, UPDATE, DELETE, CREATE, DROP).
    // Returns the rqlite result object containing "rows_affected", "last_insert_id", etc.
    nlohmann::json execute(const std::string& sql, const nlohmann::json& params = nlohmann::json::array());

    // Query SQL (SELECT).
    // Returns the rqlite result object containing "columns", "types", "values".
    nlohmann::json query(const std::string& sql, const nlohmann::json& params = nlohmann::json::array());
};

//  Lifecycle 
Database init_database();
void     create_tables(Database& db);

//  Guild row 

struct GuildSettings {
    dpp::snowflake guild_id{0};

    // General
    std::string    prefix{"!"};
    dpp::snowflake welcome_channel{0};

    // Feature flags (maps 1:1 to command folders)
    bool feat_captcha    {false};
    bool feat_chat       {false};
    bool feat_github     {false};
    bool feat_moderation {false};
    bool feat_phone      {false};
    bool feat_automod    {false};

    // Log channel IDs (if non-zero, category is enabled)
    dpp::snowflake modlog_channel   {0};
    dpp::snowflake chatlog_channel  {0};
    dpp::snowflake otherlog_channel {0};

    // Captcha config (used when feat_captcha = true)
    dpp::snowflake captcha_channel{0};
    dpp::snowflake captcha_role{0};
    dpp::snowflake captcha_message{0};

    // Ban Appeals channel ID
    dpp::snowflake appeal_channel{0};
};

// Register a guild (INSERT OR IGNORE). Returns true if newly inserted.
bool init_guild(dpp::snowflake guild_id, Database& db);

// Remove a guild row and drop its per-guild mod table if it exists.
void delete_guild(dpp::snowflake guild_id, Database& db);

// Fetch all settings for a guild. Returns nullopt if the guild row doesn't exist.
std::optional<GuildSettings> get_guild_settings(dpp::snowflake guild_id,
                                                  Database& db);

//  Feature flags 

void set_feature(dpp::snowflake guild_id, const std::string& feature,
                 bool enabled, Database& db);

bool get_feature(dpp::snowflake guild_id, const std::string& feature,
                 Database& db);

void set_welcome_channel(dpp::snowflake guild_id, dpp::snowflake channel_id, Database& db);
dpp::snowflake get_welcome_channel(dpp::snowflake guild_id, Database& db);

//  Log channels 

void set_log_channel(dpp::snowflake guild_id, const std::string& category,
                       dpp::snowflake channel_id, Database& db);

dpp::snowflake get_log_channel(dpp::snowflake guild_id, const std::string& category,
                                Database& db);

inline bool is_log_enabled(dpp::snowflake channel_id) {
    return channel_id != 0;
}

//  Captcha config 

void set_captcha_config(dpp::snowflake guild_id, dpp::snowflake channel_id,
                        dpp::snowflake role_id,   dpp::snowflake message_id,
                        Database& db);

struct CaptchaConfig {
    dpp::snowflake channel_id{0};
    dpp::snowflake role_id{0};
    dpp::snowflake message_id{0};
};

CaptchaConfig get_captcha_config(dpp::snowflake guild_id, Database& db);

//  Per-guild moderation cases 

struct ModerationCase {
    int64_t        case_id{0};
    std::string    action;       // "ban", "kick", "mute", "warn", "role"
    dpp::snowflake target_id{0};
    dpp::snowflake mod_id{0};
    std::string    reason;
    std::string    extra;        // optional metadata (e.g. duration)
    std::string    created_at;   // SQLite CURRENT_TIMESTAMP string
};

void enable_mod_cases(dpp::snowflake guild_id, Database& db);
void disable_mod_cases(dpp::snowflake guild_id, Database& db);

int64_t add_mod_case(dpp::snowflake guild_id, const std::string& action,
                     dpp::snowflake target_id, dpp::snowflake mod_id,
                     const std::string& reason, const std::string& extra,
                     Database& db);

std::optional<ModerationCase> get_mod_case(dpp::snowflake guild_id, int64_t case_id,
                                             Database& db);

std::vector<ModerationCase> get_guild_mod_cases(dpp::snowflake guild_id,
                                                 Database& db,
                                                 dpp::snowflake target_id = 0);

bool delete_mod_case(dpp::snowflake guild_id, int64_t case_id, Database& db);

//  Ban Appeals 

void set_appeal_channel(dpp::snowflake guild_id, dpp::snowflake channel_id, Database& db);
dpp::snowflake get_appeal_channel(dpp::snowflake guild_id, Database& db);

struct BanAppeal {
    int64_t        case_id{0};
    dpp::snowflake target_id{0};
    std::string    statement;
    std::string    status{"pending"}; // "pending", "accepted", "declined"
    std::string    created_at;
};

void create_appeal_table(dpp::snowflake guild_id, Database& db);
bool has_ban_appeal(dpp::snowflake guild_id, int64_t case_id, Database& db);
bool add_ban_appeal(dpp::snowflake guild_id, int64_t case_id, dpp::snowflake target_id, const std::string& statement, Database& db);
bool update_appeal_status(dpp::snowflake guild_id, int64_t case_id, const std::string& status, Database& db);
std::optional<BanAppeal> get_ban_appeal(dpp::snowflake guild_id, int64_t case_id, Database& db);