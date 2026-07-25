#include "integrations/database.hpp"
#include <dpp/dpp.h>
#include <dotenv.hpp>
#include <curl/curl.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <type_traits>

//  rqlite HTTP POST helper 

static std::string rqlite_post_raw(const std::string& url, const std::string& json_payload) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        throw std::runtime_error("Failed to initialize libcurl for rqlite");
    }

    std::string response_string;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_payload.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    auto write_cb = [](void* contents, size_t size, size_t nmemb, void* userp) -> size_t {
        size_t total_size = size * nmemb;
        static_cast<std::string*>(userp)->append(static_cast<char*>(contents), total_size);
        return total_size;
    };

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_string);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

    CURLcode res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        throw std::runtime_error(std::string("rqlite HTTP request failed: ") + curl_easy_strerror(res));
    }
    return response_string;
}

nlohmann::json Database::execute(const std::string& sql, const nlohmann::json& params) {
    nlohmann::json stmt;
    if (params.empty()) {
        stmt = sql;
    } else {
        stmt = nlohmann::json::array();
        stmt.push_back(sql);
        for (const auto& p : params) {
            stmt.push_back(p);
        }
    }
    nlohmann::json payload = nlohmann::json::array({stmt});
    std::string endpoint = url + "/v1/db/execute?timings";
    std::string resp_str = rqlite_post_raw(endpoint, payload.dump());
    nlohmann::json resp = nlohmann::json::parse(resp_str);
    if (resp.contains("results") && !resp["results"].empty()) {
        auto result = resp["results"][0];
        if (result.contains("error")) {
            throw std::runtime_error("rqlite execute error: " + result["error"].get<std::string>());
        }
        return result;
    }
    return nlohmann::json::object();
}

nlohmann::json Database::query(const std::string& sql, const nlohmann::json& params) {
    nlohmann::json stmt;
    if (params.empty()) {
        stmt = sql;
    } else {
        stmt = nlohmann::json::array();
        stmt.push_back(sql);
        for (const auto& p : params) {
            stmt.push_back(p);
        }
    }
    nlohmann::json payload = nlohmann::json::array({stmt});
    std::string endpoint = url + "/v1/db/query?timings";
    std::string resp_str = rqlite_post_raw(endpoint, payload.dump());
    nlohmann::json resp = nlohmann::json::parse(resp_str);
    if (resp.contains("results") && !resp["results"].empty()) {
        auto result = resp["results"][0];
        if (result.contains("error")) {
            throw std::runtime_error("rqlite query error: " + result["error"].get<std::string>());
        }
        return result;
    }
    return nlohmann::json::object();
}

// Helpers for JSON extraction
template <typename T>
static T parse_val(const nlohmann::json& v, T default_val = {}) {
    if (v.is_null()) return default_val;
    if constexpr (std::is_same_v<T, std::string>) {
        if (v.is_string()) return v.get<std::string>();
        return v.dump();
    } else if constexpr (std::is_same_v<T, bool>) {
        if (v.is_boolean()) return v.get<bool>();
        if (v.is_number()) return v.get<int64_t>() != 0;
        return false;
    } else if constexpr (std::is_same_v<T, int64_t> || std::is_same_v<T, uint64_t> || std::is_same_v<T, dpp::snowflake>) {
        if (v.is_number()) return static_cast<T>(v.get<int64_t>());
        if (v.is_string()) {
            try { return static_cast<T>(std::stoull(v.get<std::string>())); } catch (...) {}
        }
        return default_val;
    } else if constexpr (std::is_same_v<T, int>) {
        if (v.is_number()) return v.get<int>();
        if (v.is_string()) {
            try { return std::stoi(v.get<std::string>()); } catch (...) {}
        }
        return default_val;
    } else {
        return v.get<T>();
    }
}

static std::string mod_table(dpp::snowflake guild_id) {
    return "mod_cases_" + std::to_string(guild_id);
}

//  Lifecycle 

Database init_database() {
    std::string db_url = dotenv::getenv("RQLITE_URL");
    if (db_url.empty()) {
        const char* env_p = std::getenv("RQLITE_URL");
        if (env_p && std::string(env_p).length() > 0) {
            db_url = env_p;
        }
    }
    if (db_url.empty()) {
        db_url = "http://myrqlite-host-1:4001";
    }
    // Remove trailing slashes
    while (!db_url.empty() && db_url.back() == '/') {
        db_url.pop_back();
    }
    return Database{db_url};
}

void create_tables(Database& db) {
    db.execute(
        "CREATE TABLE IF NOT EXISTS guild_settings ("
        "  guild_id         INTEGER PRIMARY KEY,"
        "  prefix           TEXT    NOT NULL DEFAULT '!',"
        "  welcome_channel  INTEGER NOT NULL DEFAULT 0,"
        "  feat_captcha     INTEGER NOT NULL DEFAULT 0,"
        "  feat_chat        INTEGER NOT NULL DEFAULT 0,"
        "  feat_github      INTEGER NOT NULL DEFAULT 0,"
        "  feat_moderation  INTEGER NOT NULL DEFAULT 0,"
        "  feat_phone       INTEGER NOT NULL DEFAULT 0,"
        "  feat_automod     INTEGER NOT NULL DEFAULT 0,"
        "  modlog_channel   INTEGER NOT NULL DEFAULT 0,"
        "  chatlog_channel  INTEGER NOT NULL DEFAULT 0,"
        "  otherlog_channel INTEGER NOT NULL DEFAULT 0,"
        "  captcha_channel  INTEGER NOT NULL DEFAULT 0,"
        "  captcha_role     INTEGER NOT NULL DEFAULT 0,"
        "  captcha_message  INTEGER NOT NULL DEFAULT 0,"
        "  appeal_channel   INTEGER NOT NULL DEFAULT 0,"
        "  created_at       TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

//  Guild row 

bool init_guild(dpp::snowflake guild_id, Database& db) {
    auto res = db.execute("INSERT OR IGNORE INTO guild_settings (guild_id) VALUES (?)",
                          nlohmann::json::array({static_cast<uint64_t>(guild_id)}));
    return res.value("rows_affected", 0) > 0;
}

void delete_guild(dpp::snowflake guild_id, Database& db) {
    db.execute("DELETE FROM guild_settings WHERE guild_id = ?",
               nlohmann::json::array({static_cast<uint64_t>(guild_id)}));
    db.execute("DROP TABLE IF EXISTS " + mod_table(guild_id));
    db.execute("DROP TABLE IF EXISTS mod_appeals_" + std::to_string(guild_id));
}

std::optional<GuildSettings> get_guild_settings(dpp::snowflake guild_id, Database& db) {
    auto res = db.query(
        "SELECT guild_id, prefix, welcome_channel,"
        "       feat_captcha, feat_chat, feat_github, feat_moderation,"
        "       feat_phone, feat_automod,"
        "       modlog_channel, chatlog_channel, otherlog_channel,"
        "       captcha_channel, captcha_role, captcha_message, appeal_channel"
        " FROM guild_settings WHERE guild_id = ?",
        nlohmann::json::array({static_cast<uint64_t>(guild_id)})
    );

    if (!res.contains("values") || res["values"].empty()) return std::nullopt;

    const auto& row = res["values"][0];
    GuildSettings gs;
    gs.guild_id         = parse_val<dpp::snowflake>(row[0]);
    gs.prefix           = parse_val<std::string>(row[1], "!");
    gs.welcome_channel  = parse_val<dpp::snowflake>(row[2]);
    gs.feat_captcha     = parse_val<bool>(row[3]);
    gs.feat_chat        = parse_val<bool>(row[4]);
    gs.feat_github      = parse_val<bool>(row[5]);
    gs.feat_moderation  = parse_val<bool>(row[6]);
    gs.feat_phone       = parse_val<bool>(row[7]);
    gs.feat_automod     = parse_val<bool>(row[8]);
    gs.modlog_channel   = parse_val<dpp::snowflake>(row[9]);
    gs.chatlog_channel  = parse_val<dpp::snowflake>(row[10]);
    gs.otherlog_channel = parse_val<dpp::snowflake>(row[11]);
    gs.captcha_channel  = parse_val<dpp::snowflake>(row[12]);
    gs.captcha_role     = parse_val<dpp::snowflake>(row[13]);
    gs.captcha_message  = parse_val<dpp::snowflake>(row[14]);
    gs.appeal_channel   = parse_val<dpp::snowflake>(row[15]);
    return gs;
}

//  Feature flags 

void set_feature(dpp::snowflake guild_id, const std::string& feature,
                 bool enabled, Database& db) {
    static const std::vector<std::string> valid = {
        "captcha", "chat", "github", "moderation", "phone", "automod"
    };
    bool ok = false;
    for (const auto& v : valid) {
        if (v == feature) { ok = true; break; }
    }
    if (!ok) throw std::invalid_argument("Unknown feature: " + feature);

    std::string sql = "UPDATE guild_settings SET feat_" + feature + " = ? WHERE guild_id = ?";
    db.execute(sql, nlohmann::json::array({enabled ? 1 : 0, static_cast<uint64_t>(guild_id)}));
}

bool get_feature(dpp::snowflake guild_id, const std::string& feature, Database& db) {
    static const std::vector<std::string> valid = {
        "captcha", "chat", "github", "moderation", "phone", "automod"
    };
    bool ok = false;
    for (const auto& v : valid) {
        if (v == feature) { ok = true; break; }
    }
    if (!ok) return false;

    std::string sql = "SELECT feat_" + feature + " FROM guild_settings WHERE guild_id = ?";
    auto res = db.query(sql, nlohmann::json::array({static_cast<uint64_t>(guild_id)}));
    if (!res.contains("values") || res["values"].empty()) return false;
    return parse_val<bool>(res["values"][0][0]);
}

void set_welcome_channel(dpp::snowflake guild_id, dpp::snowflake channel_id, Database& db) {
    db.execute("UPDATE guild_settings SET welcome_channel = ? WHERE guild_id = ?",
               nlohmann::json::array({static_cast<uint64_t>(channel_id), static_cast<uint64_t>(guild_id)}));
}

dpp::snowflake get_welcome_channel(dpp::snowflake guild_id, Database& db) {
    auto res = db.query("SELECT welcome_channel FROM guild_settings WHERE guild_id = ?",
                        nlohmann::json::array({static_cast<uint64_t>(guild_id)}));
    if (!res.contains("values") || res["values"].empty()) return 0;
    return parse_val<dpp::snowflake>(res["values"][0][0]);
}

//  Log channels 

static std::string resolve_log_column(const std::string& category) {
    if (category == "modlogs"   || category == "modlog")   return "modlog_channel";
    if (category == "chatlogs"  || category == "chatlog")  return "chatlog_channel";
    if (category == "otherlogs" || category == "otherlog") return "otherlog_channel";
    throw std::invalid_argument("Unknown log category: " + category);
}

void set_log_channel(dpp::snowflake guild_id, const std::string& category,
                       dpp::snowflake channel_id, Database& db) {
    std::string col = resolve_log_column(category);
    std::string sql = "UPDATE guild_settings SET " + col + " = ? WHERE guild_id = ?";
    db.execute(sql, nlohmann::json::array({static_cast<uint64_t>(channel_id), static_cast<uint64_t>(guild_id)}));
}

dpp::snowflake get_log_channel(dpp::snowflake guild_id, const std::string& category, Database& db) {
    std::string col = resolve_log_column(category);
    std::string sql = "SELECT " + col + " FROM guild_settings WHERE guild_id = ?";
    auto res = db.query(sql, nlohmann::json::array({static_cast<uint64_t>(guild_id)}));
    if (!res.contains("values") || res["values"].empty()) return 0;
    return parse_val<dpp::snowflake>(res["values"][0][0]);
}

//  Captcha config 

void set_captcha_config(dpp::snowflake guild_id, dpp::snowflake channel_id,
                        dpp::snowflake role_id,   dpp::snowflake message_id,
                        Database& db) {
    db.execute(
        "UPDATE guild_settings SET captcha_channel = ?, captcha_role = ?, captcha_message = ? WHERE guild_id = ?",
        nlohmann::json::array({
            static_cast<uint64_t>(channel_id),
            static_cast<uint64_t>(role_id),
            static_cast<uint64_t>(message_id),
            static_cast<uint64_t>(guild_id)
        })
    );
}

CaptchaConfig get_captcha_config(dpp::snowflake guild_id, Database& db) {
    auto res = db.query(
        "SELECT captcha_channel, captcha_role, captcha_message FROM guild_settings WHERE guild_id = ?",
        nlohmann::json::array({static_cast<uint64_t>(guild_id)})
    );
    if (!res.contains("values") || res["values"].empty()) return CaptchaConfig{};

    const auto& row = res["values"][0];
    return CaptchaConfig{
        .channel_id = parse_val<dpp::snowflake>(row[0]),
        .role_id    = parse_val<dpp::snowflake>(row[1]),
        .message_id = parse_val<dpp::snowflake>(row[2])
    };
}

//  Per-guild moderation cases 

void enable_mod_cases(dpp::snowflake guild_id, Database& db) {
    db.execute(
        "CREATE TABLE IF NOT EXISTS " + mod_table(guild_id) + " ("
        "  case_id     INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  action      TEXT    NOT NULL,"
        "  target_id   INTEGER NOT NULL,"
        "  mod_id      INTEGER NOT NULL,"
        "  reason      TEXT    NOT NULL DEFAULT '',"
        "  extra       TEXT    NOT NULL DEFAULT '',"
        "  created_at  TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

void disable_mod_cases(dpp::snowflake guild_id, Database& db) {
    db.execute("DROP TABLE IF EXISTS " + mod_table(guild_id));
}

int64_t add_mod_case(dpp::snowflake guild_id, const std::string& action,
                     dpp::snowflake target_id, dpp::snowflake mod_id,
                     const std::string& reason, const std::string& extra,
                     Database& db) {
    auto res = db.execute(
        "INSERT INTO " + mod_table(guild_id) +
        " (action, target_id, mod_id, reason, extra) VALUES (?, ?, ?, ?, ?)",
        nlohmann::json::array({
            action,
            static_cast<uint64_t>(target_id),
            static_cast<uint64_t>(mod_id),
            reason,
            extra
        })
    );
    if (res.contains("last_insert_id")) {
        return res["last_insert_id"].get<int64_t>();
    }
    return -1;
}

std::optional<ModerationCase> get_mod_case(dpp::snowflake guild_id, int64_t case_id, Database& db) {
    auto res = db.query(
        "SELECT case_id, action, target_id, mod_id, reason, extra, created_at FROM " +
        mod_table(guild_id) + " WHERE case_id = ?",
        nlohmann::json::array({case_id})
    );
    if (!res.contains("values") || res["values"].empty()) return std::nullopt;

    const auto& row = res["values"][0];
    ModerationCase c;
    c.case_id    = parse_val<int64_t>(row[0]);
    c.action     = parse_val<std::string>(row[1]);
    c.target_id  = parse_val<dpp::snowflake>(row[2]);
    c.mod_id     = parse_val<dpp::snowflake>(row[3]);
    c.reason     = parse_val<std::string>(row[4]);
    c.extra      = parse_val<std::string>(row[5]);
    c.created_at = parse_val<std::string>(row[6]);
    return c;
}

std::vector<ModerationCase> get_guild_mod_cases(dpp::snowflake guild_id, Database& db, dpp::snowflake target_id) {
    std::string sql = "SELECT case_id, action, target_id, mod_id, reason, extra, created_at FROM " + mod_table(guild_id);
    nlohmann::json params = nlohmann::json::array();
    if (target_id != 0) {
        sql += " WHERE target_id = ?";
        params.push_back(static_cast<uint64_t>(target_id));
    }
    sql += " ORDER BY case_id DESC";

    auto res = db.query(sql, params);
    std::vector<ModerationCase> cases;
    if (!res.contains("values")) return cases;

    for (const auto& row : res["values"]) {
        ModerationCase c;
        c.case_id    = parse_val<int64_t>(row[0]);
        c.action     = parse_val<std::string>(row[1]);
        c.target_id  = parse_val<dpp::snowflake>(row[2]);
        c.mod_id     = parse_val<dpp::snowflake>(row[3]);
        c.reason     = parse_val<std::string>(row[4]);
        c.extra      = parse_val<std::string>(row[5]);
        c.created_at = parse_val<std::string>(row[6]);
        cases.push_back(c);
    }
    return cases;
}

bool delete_mod_case(dpp::snowflake guild_id, int64_t case_id, Database& db) {
    auto res = db.execute(
        "DELETE FROM " + mod_table(guild_id) + " WHERE case_id = ?",
        nlohmann::json::array({case_id})
    );
    return res.value("rows_affected", 0) > 0;
}

//  Ban Appeals 

static std::string appeal_table(dpp::snowflake guild_id) {
    return "mod_appeals_" + std::to_string(guild_id);
}

void set_appeal_channel(dpp::snowflake guild_id, dpp::snowflake channel_id, Database& db) {
    db.execute("UPDATE guild_settings SET appeal_channel = ? WHERE guild_id = ?",
               nlohmann::json::array({static_cast<uint64_t>(channel_id), static_cast<uint64_t>(guild_id)}));
}

dpp::snowflake get_appeal_channel(dpp::snowflake guild_id, Database& db) {
    auto res = db.query("SELECT appeal_channel FROM guild_settings WHERE guild_id = ?",
                        nlohmann::json::array({static_cast<uint64_t>(guild_id)}));
    if (!res.contains("values") || res["values"].empty()) return 0;
    return parse_val<dpp::snowflake>(res["values"][0][0]);
}

void create_appeal_table(dpp::snowflake guild_id, Database& db) {
    db.execute(
        "CREATE TABLE IF NOT EXISTS " + appeal_table(guild_id) + " ("
        "  case_id    INTEGER PRIMARY KEY,"
        "  target_id  INTEGER NOT NULL,"
        "  statement  TEXT    NOT NULL,"
        "  status     TEXT    NOT NULL DEFAULT 'pending',"
        "  created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

bool has_ban_appeal(dpp::snowflake guild_id, int64_t case_id, Database& db) {
    create_appeal_table(guild_id, db);
    auto res = db.query(
        "SELECT case_id FROM " + appeal_table(guild_id) + " WHERE case_id = ?",
        nlohmann::json::array({case_id})
    );
    return res.contains("values") && !res["values"].empty();
}

bool add_ban_appeal(dpp::snowflake guild_id, int64_t case_id, dpp::snowflake target_id, const std::string& statement, Database& db) {
    create_appeal_table(guild_id, db);
    auto res = db.execute(
        "INSERT INTO " + appeal_table(guild_id) + " (case_id, target_id, statement, status) VALUES (?, ?, ?, 'pending')",
        nlohmann::json::array({case_id, static_cast<uint64_t>(target_id), statement})
    );
    return res.value("rows_affected", 0) > 0;
}

bool update_appeal_status(dpp::snowflake guild_id, int64_t case_id, const std::string& status, Database& db) {
    create_appeal_table(guild_id, db);
    auto res = db.execute(
        "UPDATE " + appeal_table(guild_id) + " SET status = ? WHERE case_id = ?",
        nlohmann::json::array({status, case_id})
    );
    return res.value("rows_affected", 0) > 0;
}

std::optional<BanAppeal> get_ban_appeal(dpp::snowflake guild_id, int64_t case_id, Database& db) {
    create_appeal_table(guild_id, db);
    auto res = db.query(
        "SELECT case_id, target_id, statement, status, created_at FROM " + appeal_table(guild_id) + " WHERE case_id = ?",
        nlohmann::json::array({case_id})
    );
    if (!res.contains("values") || res["values"].empty()) return std::nullopt;

    const auto& row = res["values"][0];
    BanAppeal ba;
    ba.case_id    = parse_val<int64_t>(row[0]);
    ba.target_id  = parse_val<dpp::snowflake>(row[1]);
    ba.statement  = parse_val<std::string>(row[2]);
    ba.status     = parse_val<std::string>(row[3], "pending");
    ba.created_at = parse_val<std::string>(row[4]);
    return ba;
}