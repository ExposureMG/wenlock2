#include "integrations/database.hpp"
#include <SQLiteCpp/Database.h>
#include <SQLiteCpp/Statement.h>
#include <dpp/dpp.h>
#include <dotenv.hpp>
#include <filesystem>
#include <stdexcept>

// ── Helpers ───────────────────────────────────────────────────────────────────

static std::string mod_table(dpp::snowflake guild_id) {
    return "mod_cases_" + std::to_string(guild_id);
}

// ── Lifecycle ─────────────────────────────────────────────────────────────────

SQLite::Database init_database() {
    std::string db_name = dotenv::getenv("CLIENT_ID");
    if (db_name.empty()) {
        throw std::runtime_error("CLIENT_ID environment variable not set");
    }
    std::filesystem::create_directories("db");
    return SQLite::Database("db/" + db_name,
                            SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
}

void create_tables(SQLite::Database& db) {
    // One row per guild. Holds all guild-level config, captcha settings,
    // and a feature-enable flag for every command folder.
    db.exec(
        "CREATE TABLE IF NOT EXISTS guild_settings ("
        "  guild_id         INTEGER PRIMARY KEY,"
        "  prefix           TEXT    NOT NULL DEFAULT '!',"
        "  log_channel      INTEGER NOT NULL DEFAULT 0,"
        "  welcome_channel  INTEGER NOT NULL DEFAULT 0,"
        // ── Feature flags ──────────────────────────────────────────
        "  feat_captcha     INTEGER NOT NULL DEFAULT 0,"
        "  feat_chat        INTEGER NOT NULL DEFAULT 0,"
        "  feat_github      INTEGER NOT NULL DEFAULT 0,"
        "  feat_moderation  INTEGER NOT NULL DEFAULT 0,"
        "  feat_phone       INTEGER NOT NULL DEFAULT 0,"
        "  feat_automod     INTEGER NOT NULL DEFAULT 0,"
        // ── Log flags bitmask (bit0=modlogs, bit1=chatlogs, bit2=otherlogs) ──
        "  log_flags        INTEGER NOT NULL DEFAULT 0,"
        // ── Captcha config (relevant when feat_captcha = 1) ────────
        "  captcha_channel  INTEGER NOT NULL DEFAULT 0,"
        "  captcha_role     INTEGER NOT NULL DEFAULT 0,"
        "  captcha_message  INTEGER NOT NULL DEFAULT 0,"
        "  created_at       TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

    // Per-guild mod tables (mod_cases_<guild_id>) are created on demand
    // via enable_mod_cases() — they are NOT created here.
}

// ── Guild row ─────────────────────────────────────────────────────────────────

bool init_guild(dpp::snowflake guild_id, SQLite::Database& db) {
    // INSERT OR IGNORE so calling this twice is safe
    SQLite::Statement stmt(db,
        "INSERT OR IGNORE INTO guild_settings (guild_id) VALUES (?)");
    stmt.bind(1, static_cast<int64_t>(guild_id));
    stmt.exec();
    return db.getChanges() > 0; // true = newly registered
}

void delete_guild(dpp::snowflake guild_id, SQLite::Database& db) {
    // Remove the guild's settings row
    SQLite::Statement stmt(db, "DELETE FROM guild_settings WHERE guild_id = ?");
    stmt.bind(1, static_cast<int64_t>(guild_id));
    stmt.exec();

    // Drop the guild's per-guild mod table if it was ever created
    db.exec("DROP TABLE IF EXISTS " + mod_table(guild_id));
}

std::optional<GuildSettings> get_guild_settings(dpp::snowflake guild_id,
                                                  SQLite::Database& db) {
    SQLite::Statement stmt(db,
        "SELECT guild_id, prefix, log_channel, welcome_channel,"
        "       feat_captcha, feat_chat, feat_github, feat_moderation,"
        "       feat_phone, feat_automod, log_flags,"
        "       captcha_channel, captcha_role, captcha_message"
        " FROM guild_settings WHERE guild_id = ?");
    stmt.bind(1, static_cast<int64_t>(guild_id));

    if (!stmt.executeStep()) return std::nullopt;

    GuildSettings gs;
    gs.guild_id         = static_cast<dpp::snowflake>(stmt.getColumn(0).getInt64());
    gs.prefix           = stmt.getColumn(1).getString();
    gs.log_channel      = static_cast<dpp::snowflake>(stmt.getColumn(2).getInt64());
    gs.welcome_channel  = static_cast<dpp::snowflake>(stmt.getColumn(3).getInt64());
    gs.feat_captcha     = stmt.getColumn(4).getInt() != 0;
    gs.feat_chat        = stmt.getColumn(5).getInt() != 0;
    gs.feat_github      = stmt.getColumn(6).getInt() != 0;
    gs.feat_moderation  = stmt.getColumn(7).getInt() != 0;
    gs.feat_phone       = stmt.getColumn(8).getInt() != 0;
    gs.feat_automod     = stmt.getColumn(9).getInt() != 0;
    gs.log_flags        = stmt.getColumn(10).getInt();
    gs.captcha_channel  = static_cast<dpp::snowflake>(stmt.getColumn(11).getInt64());
    gs.captcha_role     = static_cast<dpp::snowflake>(stmt.getColumn(12).getInt64());
    gs.captcha_message  = static_cast<dpp::snowflake>(stmt.getColumn(13).getInt64());
    return gs;
}

// ── Feature flags ─────────────────────────────────────────────────────────────

void set_feature(dpp::snowflake guild_id, const std::string& feature,
                 bool enabled, SQLite::Database& db) {
    // Validate feature name to prevent SQL injection via column name
    static const std::vector<std::string> valid_features = {
        "captcha", "chat", "github", "moderation", "phone", "automod"
    };
    bool valid = false;
    for (const auto& f : valid_features) {
        if (f == feature) { valid = true; break; }
    }
    if (!valid) return;

    std::string col = "feat_" + feature;
    SQLite::Statement stmt(db,
        "UPDATE guild_settings SET " + col + " = ? WHERE guild_id = ?");
    stmt.bind(1, enabled ? 1 : 0);
    stmt.bind(2, static_cast<int64_t>(guild_id));
    stmt.exec();

    // If moderation was just enabled, create the per-guild table automatically
    if (feature == "moderation" && enabled) {
        enable_mod_cases(guild_id, db);
    }
    // If moderation was disabled, drop the table to free space
    if (feature == "moderation" && !enabled) {
        disable_mod_cases(guild_id, db);
    }
}

bool get_feature(dpp::snowflake guild_id, const std::string& feature,
                 SQLite::Database& db) {
    static const std::vector<std::string> valid_features = {
        "captcha", "chat", "github", "moderation", "phone", "automod"
    };
    bool valid = false;
    for (const auto& f : valid_features) {
        if (f == feature) { valid = true; break; }
    }
    if (!valid) return false;

    std::string col = "feat_" + feature;
    SQLite::Statement stmt(db,
        "SELECT " + col + " FROM guild_settings WHERE guild_id = ?");
    stmt.bind(1, static_cast<int64_t>(guild_id));
    if (stmt.executeStep()) {
        return stmt.getColumn(0).getInt() != 0;
    }
    return false;
}

// ── Captcha config ────────────────────────────────────────────────────────────

void set_captcha_config(dpp::snowflake guild_id, dpp::snowflake channel_id,
                        dpp::snowflake role_id,   dpp::snowflake message_id,
                        SQLite::Database& db) {
    SQLite::Statement stmt(db,
        "UPDATE guild_settings"
        " SET captcha_channel = ?, captcha_role = ?, captcha_message = ?"
        " WHERE guild_id = ?");
    stmt.bind(1, static_cast<int64_t>(channel_id));
    stmt.bind(2, static_cast<int64_t>(role_id));
    stmt.bind(3, static_cast<int64_t>(message_id));
    stmt.bind(4, static_cast<int64_t>(guild_id));
    stmt.exec();
}

CaptchaConfig get_captcha_config(dpp::snowflake guild_id, SQLite::Database& db) {
    SQLite::Statement stmt(db,
        "SELECT captcha_channel, captcha_role, captcha_message"
        " FROM guild_settings WHERE guild_id = ?");
    stmt.bind(1, static_cast<int64_t>(guild_id));
    if (stmt.executeStep()) {
        return {
            static_cast<dpp::snowflake>(stmt.getColumn(0).getInt64()),
            static_cast<dpp::snowflake>(stmt.getColumn(1).getInt64()),
            static_cast<dpp::snowflake>(stmt.getColumn(2).getInt64())
        };
    }
    return {0, 0, 0};
}

// ── Log flags ─────────────────────────────────────────────────────────────────

void set_log_flag(dpp::snowflake guild_id, int flag_bit, bool enabled,
                  SQLite::Database& db) {
    // Read-modify-write: flip only the requested bit
    int current = get_log_flags(guild_id, db);
    int updated = enabled ? (current | flag_bit) : (current & ~flag_bit);

    SQLite::Statement stmt(db,
        "UPDATE guild_settings SET log_flags = ? WHERE guild_id = ?");
    stmt.bind(1, updated);
    stmt.bind(2, static_cast<int64_t>(guild_id));
    stmt.exec();
}

int get_log_flags(dpp::snowflake guild_id, SQLite::Database& db) {
    SQLite::Statement stmt(db,
        "SELECT log_flags FROM guild_settings WHERE guild_id = ?");
    stmt.bind(1, static_cast<int64_t>(guild_id));
    if (stmt.executeStep()) {
        return stmt.getColumn(0).getInt();
    }
    return 0;
}

// ── Per-guild moderation case tables ─────────────────────────────────────────

void enable_mod_cases(dpp::snowflake guild_id, SQLite::Database& db) {
    std::string t = mod_table(guild_id);
    db.exec(
        "CREATE TABLE IF NOT EXISTS " + t + " ("
        "  case_id    INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  action     TEXT    NOT NULL,"
        "  target_id  INTEGER NOT NULL,"
        "  mod_id     INTEGER NOT NULL,"
        "  reason     TEXT    NOT NULL DEFAULT 'No reason provided',"
        "  extra      TEXT,"
        "  created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
    // Index on target_id for fast per-user history queries
    db.exec("CREATE INDEX IF NOT EXISTS " + t + "_target"
            " ON " + t + "(target_id)");
}

void disable_mod_cases(dpp::snowflake guild_id, SQLite::Database& db) {
    db.exec("DROP TABLE IF EXISTS " + mod_table(guild_id));
}

static int64_t next_case_id(dpp::snowflake guild_id, SQLite::Database& db) {
    // case_id is AUTOINCREMENT so SQLite handles uniqueness;
    // we just return the last inserted rowid after insert.
    // This helper is kept for legacy compatibility but unused in add_mod_case below.
    (void)guild_id; (void)db;
    return -1;
}

int64_t add_mod_case(dpp::snowflake guild_id, const std::string& action,
                     dpp::snowflake target_id, dpp::snowflake mod_id,
                     const std::string& reason, const std::string& extra,
                     SQLite::Database& db) {
    try {
        std::string t = mod_table(guild_id);
        SQLite::Statement stmt(db,
            "INSERT INTO " + t +
            " (action, target_id, mod_id, reason, extra)"
            " VALUES (?, ?, ?, ?, ?)");
        stmt.bind(1, action);
        stmt.bind(2, static_cast<int64_t>(target_id));
        stmt.bind(3, static_cast<int64_t>(mod_id));
        stmt.bind(4, reason);
        stmt.bind(5, extra.empty() ? "" : extra);
        stmt.exec();
        return db.getLastInsertRowid(); // AUTOINCREMENT case_id
    } catch (...) {
        return -1;
    }
}

std::optional<ModerationCase> get_mod_case(dpp::snowflake guild_id, int64_t case_id,
                                            SQLite::Database& db) {
    std::string t = mod_table(guild_id);
    SQLite::Statement stmt(db,
        "SELECT case_id, action, target_id, mod_id, reason, extra, created_at"
        " FROM " + t + " WHERE case_id = ?");
    stmt.bind(1, case_id);

    if (!stmt.executeStep()) return std::nullopt;

    ModerationCase mc;
    mc.case_id    = stmt.getColumn(0).getInt64();
    mc.action     = stmt.getColumn(1).getString();
    mc.target_id  = static_cast<dpp::snowflake>(stmt.getColumn(2).getInt64());
    mc.mod_id     = static_cast<dpp::snowflake>(stmt.getColumn(3).getInt64());
    mc.reason     = stmt.getColumn(4).getString();
    mc.extra      = stmt.getColumn(5).isNull() ? "" : stmt.getColumn(5).getString();
    mc.created_at = stmt.getColumn(6).getString();
    return mc;
}

std::vector<ModerationCase> get_guild_mod_cases(dpp::snowflake guild_id,
                                                 SQLite::Database& db,
                                                 dpp::snowflake target_id) {
    std::string t = mod_table(guild_id);
    std::string sql =
        "SELECT case_id, action, target_id, mod_id, reason, extra, created_at"
        " FROM " + t;
    if (target_id != 0) sql += " WHERE target_id = ?";
    sql += " ORDER BY case_id DESC";

    SQLite::Statement stmt(db, sql);
    if (target_id != 0) stmt.bind(1, static_cast<int64_t>(target_id));

    std::vector<ModerationCase> results;
    while (stmt.executeStep()) {
        ModerationCase mc;
        mc.case_id    = stmt.getColumn(0).getInt64();
        mc.action     = stmt.getColumn(1).getString();
        mc.target_id  = static_cast<dpp::snowflake>(stmt.getColumn(2).getInt64());
        mc.mod_id     = static_cast<dpp::snowflake>(stmt.getColumn(3).getInt64());
        mc.reason     = stmt.getColumn(4).getString();
        mc.extra      = stmt.getColumn(5).isNull() ? "" : stmt.getColumn(5).getString();
        mc.created_at = stmt.getColumn(6).getString();
        results.push_back(mc);
    }
    return results;
}

bool delete_mod_case(dpp::snowflake guild_id, int64_t case_id, SQLite::Database& db) {
    std::string t = mod_table(guild_id);
    SQLite::Statement stmt(db, "DELETE FROM " + t + " WHERE case_id = ?");
    stmt.bind(1, case_id);
    stmt.exec();
    return db.getChanges() > 0;
}