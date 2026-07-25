#include "api.hpp"
#include "log.hpp"
#include <dotenv.hpp>
#include <dpp/dpp.h>
#include <dpp/json.h>
#include <curl/curl.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

static std::atomic<bool> s_api_running{false};
static int s_server_fd = -1;
static std::thread s_api_thread;

//  Base64 & Crypto Helpers 

static std::string base64url_decode(const std::string& input) {
    std::string base64 = input;
    std::replace(base64.begin(), base64.end(), '-', '+');
    std::replace(base64.begin(), base64.end(), '_', '/');
    while (base64.length() % 4 != 0) {
        base64.push_back('=');
    }
    static const std::string b64_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                         "abcdefghijklmnopqrstuvwxyz"
                                         "0123456789+/";
    std::string out;
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) T[b64_chars[i]] = i;

    int val = 0, valb = -8;
    for (unsigned char c : base64) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(char((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

static std::string hmac_sha256_base64url(const std::string& key, const std::string& data) {
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int hash_len = 0;
    HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
         reinterpret_cast<const unsigned char*>(data.data()), data.size(),
         hash, &hash_len);

    static const char b64_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string b64;
    int val = 0, valb = -6;
    for (unsigned int i = 0; i < hash_len; i++) {
        val = (val << 8) + hash[i];
        valb += 8;
        while (valb >= 0) {
            b64.push_back(b64_chars[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) {
        b64.push_back(b64_chars[((val << 8) >> (valb + 8)) & 0x3F]);
    }
    std::replace(b64.begin(), b64.end(), '+', '-');
    std::replace(b64.begin(), b64.end(), '/', '_');
    while (!b64.empty() && b64.back() == '=') {
        b64.pop_back();
    }
    return b64;
}

// Extract numeric Discord user ID from string (e.g. "discord/123456" -> "123456")
static std::string extract_user_id(const std::string& str) {
    std::string id;
    for (char c : str) {
        if (std::isdigit(static_cast<unsigned char>(c))) {
            id.push_back(c);
        } else if (!id.empty()) {
            break;
        }
    }
    return id;
}

// Verify JWT token signature and extract user_id
static std::string verify_jwt_token(const std::string& token) {
    std::string secret = dotenv::getenv("JWT_SECRET");
    if (secret.empty()) {
        const char* env_p = std::getenv("JWT_SECRET");
        if (env_p) secret = env_p;
    }
    if (secret.empty()) {
        secret = "change-me-jwt-secret";
    }

    size_t dot1 = token.find('.');
    if (dot1 == std::string::npos) return "";
    size_t dot2 = token.find('.', dot1 + 1);
    if (dot2 == std::string::npos) return "";

    std::string header_b64  = token.substr(0, dot1);
    std::string payload_b64 = token.substr(dot1 + 1, dot2 - dot1 - 1);
    std::string signature   = token.substr(dot2 + 1);

    std::string expected_sig = hmac_sha256_base64url(secret, header_b64 + "." + payload_b64);
    if (signature != expected_sig) {
        Log::Warn("JWT signature mismatch");
        return "";
    }

    try {
        std::string payload_json_str = base64url_decode(payload_b64);
        auto payload = nlohmann::json::parse(payload_json_str);

        if (payload.contains("sub")) {
            std::string sub = payload["sub"].get<std::string>();
            std::string uid = extract_user_id(sub);
            if (!uid.empty()) return uid;
        }
        if (payload.contains("user_id")) {
            return extract_user_id(payload["user_id"].get<std::string>());
        }
        if (payload.contains("id")) {
            return extract_user_id(payload["id"].get<std::string>());
        }
    } catch (const std::exception& e) {
        Log::Error("Failed to parse JWT payload: {}", e.what());
    }

    return "";
}

// Fallback: Verify Discord OAuth token via Discord REST API
static std::string verify_discord_oauth(const std::string& token) {
    CURL* curl = curl_easy_init();
    if (!curl) return "";

    std::string response_string;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());

    curl_easy_setopt(curl, CURLOPT_URL, "https://discord.com/api/v10/users/@me");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    auto write_cb = [](void* contents, size_t size, size_t nmemb, void* userp) -> size_t {
        size_t total_size = size * nmemb;
        static_cast<std::string*>(userp)->append(static_cast<char*>(contents), total_size);
        return total_size;
    };

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_string);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

    CURLcode res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res == CURLE_OK) {
        try {
            auto j = nlohmann::json::parse(response_string);
            if (j.contains("id")) {
                return j["id"].get<std::string>();
            }
        } catch (...) {}
    }
    return "";
}

// Authenticate request token (tries JWT first, then Discord OAuth)
static std::string authenticate_request_token(const std::string& token) {
    if (token.empty()) return "";
    std::string uid = verify_jwt_token(token);
    if (!uid.empty()) return uid;
    return verify_discord_oauth(token);
}

// Check if user has MANAGE_GUILD (0x20) or ADMINISTRATOR (0x8) or is Owner on guild
static bool check_user_guild_permission(const std::string& user_id_str, dpp::snowflake guild_id) {
    if (user_id_str.empty() || guild_id == 0) return false;
    std::string bot_token = dotenv::getenv("TOKEN");
    if (bot_token.empty()) return false;

    // 1. Fetch Guild info to check owner_id
    CURL* curl = curl_easy_init();
    if (!curl) return false;

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, ("Authorization: Bot " + bot_token).c_str());

    std::string g_resp;
    curl_easy_setopt(curl, CURLOPT_URL, ("https://discord.com/api/v10/guilds/" + std::to_string(guild_id)).c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    auto write_cb = [](void* contents, size_t size, size_t nmemb, void* userp) -> size_t {
        size_t total_size = size * nmemb;
        static_cast<std::string*>(userp)->append(static_cast<char*>(contents), total_size);
        return total_size;
    };
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &g_resp);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

    CURLcode res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res == CURLE_OK) {
        try {
            auto g_json = nlohmann::json::parse(g_resp);
            if (g_json.contains("owner_id")) {
                std::string owner_id = g_json["owner_id"].get<std::string>();
                if (owner_id == user_id_str) return true;
            }
        } catch (...) {}
    }

    // 2. Fetch Guild Member info to check permissions
    curl = curl_easy_init();
    if (!curl) return false;

    headers = nullptr;
    headers = curl_slist_append(headers, ("Authorization: Bot " + bot_token).c_str());

    std::string m_resp;
    curl_easy_setopt(curl, CURLOPT_URL, ("https://discord.com/api/v10/guilds/" + std::to_string(guild_id) + "/members/" + user_id_str).c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &m_resp);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

    res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res == CURLE_OK) {
        try {
            auto m_json = nlohmann::json::parse(m_resp);
            if (m_json.contains("permissions")) {
                uint64_t perms = std::stoull(m_json["permissions"].get<std::string>());
                // 0x20 = MANAGE_GUILD, 0x8 = ADMINISTRATOR
                if ((perms & 0x20) || (perms & 0x8)) {
                    return true;
                }
            }
        } catch (...) {}
    }

    return false;
}

static nlohmann::json fetch_guild_channels(dpp::snowflake guild_id) {
    std::string bot_token = dotenv::getenv("TOKEN");
    if (bot_token.empty()) return nlohmann::json::array();

    CURL* curl = curl_easy_init();
    if (!curl) return nlohmann::json::array();

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, ("Authorization: Bot " + bot_token).c_str());

    std::string resp_str;
    std::string url = "https://discord.com/api/v10/guilds/" + std::to_string(guild_id) + "/channels";

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    auto write_cb = [](void* contents, size_t size, size_t nmemb, void* userp) -> size_t {
        size_t total_size = size * nmemb;
        static_cast<std::string*>(userp)->append(static_cast<char*>(contents), total_size);
        return total_size;
    };

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp_str);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

    CURLcode res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res == CURLE_OK) {
        try {
            auto j = nlohmann::json::parse(resp_str);
            if (j.is_array()) {
                nlohmann::json channels = nlohmann::json::array();
                for (const auto& item : j) {
                    nlohmann::json chan = {
                        {"id", item.value("id", "")},
                        {"name", item.value("name", "")},
                        {"type", item.value("type", 0)},
                        {"position", item.value("position", 0)},
                        {"parent_id", item.value("parent_id", "")}
                    };
                    channels.push_back(chan);
                }
                return channels;
            }
        } catch (...) {}
    }
    return nlohmann::json::array();
}

//  HTTP Server Handler 

struct HttpRequest {
    std::string method;
    std::string path;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;

    std::string get_header(const std::string& name) const {
        for (const auto& [k, v] : headers) {
            std::string k_lower = k;
            std::string name_lower = name;
            std::transform(k_lower.begin(), k_lower.end(), k_lower.begin(), ::tolower);
            std::transform(name_lower.begin(), name_lower.end(), name_lower.begin(), ::tolower);
            if (k_lower == name_lower) return v;
        }
        return "";
    }

    std::string get_token() const {
        std::string auth = get_header("Authorization");
        if (auth.find("Bearer ") == 0) {
            return auth.substr(7);
        }
        std::string cookie = get_header("Cookie");
        if (!cookie.empty()) {
            size_t pos = cookie.find("access_token=");
            if (pos == std::string::npos) pos = cookie.find("auth_token=");
            if (pos == std::string::npos) pos = cookie.find("token=");
            if (pos != std::string::npos) {
                size_t start = cookie.find('=', pos) + 1;
                size_t end = cookie.find(';', start);
                return cookie.substr(start, (end == std::string::npos) ? std::string::npos : end - start);
            }
        }
        return "";
    }
};

static void send_http_response(int client_fd, int status_code, const std::string& content_type, const std::string& body) {
    std::ostringstream ss;
    std::string status_text = (status_code == 200) ? "OK" :
                              (status_code == 400) ? "Bad Request" :
                              (status_code == 401) ? "Unauthorized" :
                              (status_code == 403) ? "Forbidden" :
                              (status_code == 404) ? "Not Found" : "Internal Server Error";

    ss << "HTTP/1.1 " << status_code << " " << status_text << "\r\n";
    ss << "Content-Type: " << content_type << "\r\n";
    ss << "Content-Length: " << body.size() << "\r\n";
    ss << "Access-Control-Allow-Origin: *\r\n";
    ss << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
    ss << "Access-Control-Allow-Headers: Authorization, Content-Type, Cookie\r\n";
    ss << "Connection: close\r\n\r\n";
    ss << body;

    std::string resp = ss.str();
    write(client_fd, resp.c_str(), resp.size());
}

static nlohmann::json fetch_user_guilds(const std::string& token, dpp::cluster& bot) {
    nlohmann::json result = nlohmann::json::array();
    if (token.empty()) return result;

    // 1. Try fetching via Discord User OAuth API first: GET https://discord.com/api/v10/users/@me/guilds
    CURL* curl = curl_easy_init();
    if (curl) {
        struct curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());

        std::string resp_str;
        curl_easy_setopt(curl, CURLOPT_URL, "https://discord.com/api/v10/users/@me/guilds");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

        auto write_cb = [](void* contents, size_t size, size_t nmemb, void* userp) -> size_t {
            size_t total_size = size * nmemb;
            static_cast<std::string*>(userp)->append(static_cast<char*>(contents), total_size);
            return total_size;
        };

        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write_cb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp_str);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

        CURLcode res = curl_easy_perform(curl);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (res == CURLE_OK) {
            try {
                auto j = nlohmann::json::parse(resp_str);
                if (j.is_array()) {
                    for (const auto& item : j) {
                        bool owner = item.value("owner", false);
                        std::string perms_str = item.value("permissions", "0");
                        uint64_t perms = 0;
                        try { perms = std::stoull(perms_str); } catch (...) {}

                        // Check Manage Server (0x20), Admin (0x8) or Owner
                        if (owner || (perms & 0x20) || (perms & 0x8)) {
                            std::string gid_str = item.value("id", "");
                            std::string gname = item.value("name", "");
                            std::string icon_hash = item.value("icon", "");

                            std::string icon_url = "";
                            if (!icon_hash.empty()) {
                                icon_url = "https://cdn.discordapp.com/icons/" + gid_str + "/" + icon_hash + ".png";
                            }

                            dpp::snowflake gid(gid_str);
                            bool bot_installed = (dpp::find_guild(gid) != nullptr);

                            nlohmann::json g_item = {
                                {"id", gid_str},
                                {"name", gname},
                                {"icon", icon_url},
                                {"owner", owner},
                                {"bot_installed", bot_installed}
                            };
                            result.push_back(g_item);
                        }
                    }
                }
            } catch (...) {}
        }
    }

    return result;
}

static void handle_client_connection(int client_fd, dpp::cluster& bot, Database& db, std::mutex& db_mutex) {
    char buffer[8192];
    ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer) - 1);
    if (bytes_read <= 0) {
        close(client_fd);
        return;
    }
    buffer[bytes_read] = '\0';

    std::string req_str(buffer);
    std::istringstream stream(req_str);
    HttpRequest req;
    stream >> req.method >> req.path;

    std::string line;
    std::getline(stream, line); // finish request line

    while (std::getline(stream, line) && line != "\r" && !line.empty()) {
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string k = line.substr(0, colon);
            std::string v = line.substr(colon + 1);
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
            req.headers.push_back({k, v});
        }
    }

    size_t body_pos = req_str.find("\r\n\r\n");
    if (body_pos != std::string::npos) {
        req.body = req_str.substr(body_pos + 4);
    }

    // Handle OPTIONS CORS preflight
    if (req.method == "OPTIONS") {
        send_http_response(client_fd, 200, "text/plain", "");
        close(client_fd);
        return;
    }

    // GET /auth/check/*
    if (req.path.rfind("/auth/check/", 0) == 0) {
        send_http_response(client_fd, 200, "text/plain", "verified");
        close(client_fd);
        return;
    }

    // GET /api/me
    if (req.method == "GET" && req.path == "/api/me") {
        std::string token = req.get_token();
        std::string user_id = authenticate_request_token(token);
        if (user_id.empty()) {
            send_http_response(client_fd, 401, "application/json", "{\"error\":\"Unauthorized\"}");
        } else {
            nlohmann::json j = {{"user_id", user_id}, {"authenticated", true}};
            send_http_response(client_fd, 200, "application/json", j.dump());
        }
        close(client_fd);
        return;
    }

    // GET /api/user/guilds
    if (req.method == "GET" && (req.path == "/api/user/guilds" || req.path == "/api/me/guilds")) {
        std::string token = req.get_token();
        nlohmann::json guilds = fetch_user_guilds(token, bot);
        nlohmann::json resp = {{"guilds", guilds}};
        send_http_response(client_fd, 200, "application/json", resp.dump());
        close(client_fd);
        return;
    }

    // Routes: /api/guilds/:guild_id/channels
    if (req.path.rfind("/api/guilds/", 0) == 0 && req.path.find("/channels") != std::string::npos) {
        size_t start = 12; // length of "/api/guilds/"
        size_t end = req.path.find("/channels", start);
        std::string guild_id_str = req.path.substr(start, end - start);
        dpp::snowflake guild_id(guild_id_str);

        std::string token = req.get_token();
        std::string user_id = authenticate_request_token(token);

        if (user_id.empty()) {
            send_http_response(client_fd, 401, "application/json", "{\"error\":\"Unauthorized\"}");
            close(client_fd);
            return;
        }

        if (!check_user_guild_permission(user_id, guild_id)) {
            send_http_response(client_fd, 403, "application/json", "{\"error\":\"Forbidden: Manage Server permission required\"}");
            close(client_fd);
            return;
        }

        if (req.method == "GET") {
            auto channels = fetch_guild_channels(guild_id);
            nlohmann::json resp = {
                {"guild_id", std::to_string(guild_id)},
                {"channels", channels}
            };
            send_http_response(client_fd, 200, "application/json", resp.dump());
        } else {
            send_http_response(client_fd, 405, "application/json", "{\"error\":\"Method Not Allowed\"}");
        }

        close(client_fd);
        return;
    }

    // Routes: /api/guilds/:guild_id/logs
    if (req.path.rfind("/api/guilds/", 0) == 0 && req.path.find("/logs") != std::string::npos) {
        size_t start = 12;
        size_t end = req.path.find("/logs", start);
        std::string guild_id_str = req.path.substr(start, end - start);
        dpp::snowflake guild_id(guild_id_str);

        std::string token = req.get_token();
        std::string user_id = authenticate_request_token(token);

        if (user_id.empty()) {
            send_http_response(client_fd, 401, "application/json", "{\"error\":\"Unauthorized\"}");
            close(client_fd);
            return;
        }

        if (!check_user_guild_permission(user_id, guild_id)) {
            send_http_response(client_fd, 403, "application/json", "{\"error\":\"Forbidden: Manage Server permission required\"}");
            close(client_fd);
            return;
        }

        if (req.method == "GET") {
            std::optional<GuildSettings> gs;
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                init_guild(guild_id, db);
                gs = get_guild_settings(guild_id, db);
            }

            nlohmann::json logs = {
                {"modlog_channel",   gs ? gs->modlog_channel.str()   : "0"},
                {"chatlog_channel",  gs ? gs->chatlog_channel.str()  : "0"},
                {"otherlog_channel", gs ? gs->otherlog_channel.str() : "0"},
                {"welcome_channel",  gs ? gs->welcome_channel.str()  : "0"},
                {"appeal_channel",   gs ? gs->appeal_channel.str()   : "0"}
            };

            nlohmann::json resp = {
                {"guild_id", std::to_string(guild_id)},
                {"logs", logs}
            };
            send_http_response(client_fd, 200, "application/json", resp.dump());

        } else if (req.method == "POST") {
            try {
                auto body_j = nlohmann::json::parse(req.body);
                {
                    std::lock_guard<std::mutex> lock(db_mutex);
                    init_guild(guild_id, db);

                    if (body_j.contains("category") && body_j.contains("channel_id")) {
                        std::string cat = body_j["category"].get<std::string>();
                        dpp::snowflake cid(body_j["channel_id"].get<std::string>());
                        if (cat == "welcome" || cat == "welcomer") {
                            set_welcome_channel(guild_id, cid, db);
                        } else if (cat == "appeal" || cat == "appeals") {
                            set_appeal_channel(guild_id, cid, db);
                        } else {
                            set_log_channel(guild_id, cat, cid, db);
                        }
                    }
                    if (body_j.contains("modlog_channel")) {
                        dpp::snowflake cid(body_j["modlog_channel"].get<std::string>());
                        set_log_channel(guild_id, "modlogs", cid, db);
                    }
                    if (body_j.contains("chatlog_channel")) {
                        dpp::snowflake cid(body_j["chatlog_channel"].get<std::string>());
                        set_log_channel(guild_id, "chatlogs", cid, db);
                    }
                    if (body_j.contains("otherlog_channel")) {
                        dpp::snowflake cid(body_j["otherlog_channel"].get<std::string>());
                        set_log_channel(guild_id, "otherlogs", cid, db);
                    }
                    if (body_j.contains("welcome_channel")) {
                        dpp::snowflake cid(body_j["welcome_channel"].get<std::string>());
                        set_welcome_channel(guild_id, cid, db);
                    }
                    if (body_j.contains("appeal_channel")) {
                        dpp::snowflake cid(body_j["appeal_channel"].get<std::string>());
                        set_appeal_channel(guild_id, cid, db);
                    }
                }

                std::optional<GuildSettings> gs;
                {
                    std::lock_guard<std::mutex> lock(db_mutex);
                    gs = get_guild_settings(guild_id, db);
                }

                nlohmann::json logs = {
                    {"modlog_channel",   gs ? gs->modlog_channel.str()   : "0"},
                    {"chatlog_channel",  gs ? gs->chatlog_channel.str()  : "0"},
                    {"otherlog_channel", gs ? gs->otherlog_channel.str() : "0"},
                    {"welcome_channel",  gs ? gs->welcome_channel.str()  : "0"},
                    {"appeal_channel",   gs ? gs->appeal_channel.str()   : "0"}
                };

                nlohmann::json resp = {
                    {"success", true},
                    {"guild_id", std::to_string(guild_id)},
                    {"logs", logs}
                };
                send_http_response(client_fd, 200, "application/json", resp.dump());

            } catch (const std::exception& e) {
                send_http_response(client_fd, 400, "application/json", "{\"error\":\"Invalid JSON body\"}");
            }
        } else {
            send_http_response(client_fd, 405, "application/json", "{\"error\":\"Method Not Allowed\"}");
        }

        close(client_fd);
        return;
    }

    // Routes: /api/guilds/:guild_id/appeal
    if (req.path.rfind("/api/guilds/", 0) == 0 && req.path.find("/appeal") != std::string::npos) {
        size_t start = 12;
        size_t end = req.path.find("/appeal", start);
        std::string guild_id_str = req.path.substr(start, end - start);
        dpp::snowflake guild_id(guild_id_str);

        if (req.method != "POST") {
            send_http_response(client_fd, 405, "application/json", "{\"error\":\"Method Not Allowed\"}");
            close(client_fd);
            return;
        }

        std::string token = req.get_token();
        std::string user_id = authenticate_request_token(token);

        if (user_id.empty()) {
            send_http_response(client_fd, 401, "application/json", "{\"error\":\"Unauthorized: Please log in via Discord OAuth first.\"}");
            close(client_fd);
            return;
        }

        try {
            auto body_j = nlohmann::json::parse(req.body);
            if (!body_j.contains("case_id") || !body_j.contains("statement")) {
                send_http_response(client_fd, 400, "application/json", "{\"error\":\"Missing required fields: case_id and statement\"}");
                close(client_fd);
                return;
            }

            int64_t case_id = body_j["case_id"].is_number() ? body_j["case_id"].get<int64_t>() : std::stoll(body_j["case_id"].get<std::string>());
            std::string statement = body_j["statement"].get<std::string>();

            dpp::snowflake appeal_chan = 0;
            std::optional<ModerationCase> mod_case;
            bool already_appealed = false;

            {
                std::lock_guard<std::mutex> lock(db_mutex);
                init_guild(guild_id, db);
                appeal_chan = get_appeal_channel(guild_id, db);
                mod_case = get_mod_case(guild_id, case_id, db);
                already_appealed = has_ban_appeal(guild_id, case_id, db);
            }

            if (appeal_chan == 0) {
                send_http_response(client_fd, 400, "application/json", "{\"error\":\"Ban appeals channel is not configured for this server.\"}");
                close(client_fd);
                return;
            }

            if (!mod_case.has_value() || mod_case->action != "ban") {
                send_http_response(client_fd, 400, "application/json", "{\"error\":\"Invalid ban case ID or specified case is not a ban.\"}");
                close(client_fd);
                return;
            }

            if (user_id != mod_case->target_id.str()) {
                send_http_response(client_fd, 403, "application/json", "{\"error\":\"Forbidden: You can only submit a ban appeal for your own ban case.\"}");
                close(client_fd);
                return;
            }

            if (already_appealed) {
                send_http_response(client_fd, 400, "application/json", "{\"error\":\"An appeal has already been submitted for this ban case.\"}");
                close(client_fd);
                return;
            }

            {
                std::lock_guard<std::mutex> lock(db_mutex);
                add_ban_appeal(guild_id, case_id, mod_case->target_id, statement, db);
            }

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::yellow)
                .set_title("🔨 Ban Appeal — Case #" + std::to_string(case_id))
                .set_description("A ban appeal statement has been submitted.")
                .add_field("Appellant", "<@" + mod_case->target_id.str() + "> (`" + mod_case->target_id.str() + "`)", false)
                .add_field("Original Ban Reason", mod_case->reason.empty() ? "*[No reason provided]*" : mod_case->reason, false)
                .add_field("Appeal Statement", statement, false)
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Case #" + std::to_string(case_id) + " • Wenlock Ban Appeals")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            dpp::message msg(appeal_chan, embed);

            dpp::component accept_btn, decline_btn;
            accept_btn.set_type(dpp::cot_button)
                      .set_label("Accept Appeal")
                      .set_style(dpp::cos_success)
                      .set_id("appeal_accept_" + std::to_string(case_id) + "_" + mod_case->target_id.str());

            decline_btn.set_type(dpp::cot_button)
                       .set_label("Decline Appeal")
                       .set_style(dpp::cos_danger)
                       .set_id("appeal_decline_" + std::to_string(case_id) + "_" + mod_case->target_id.str());

            msg.add_component(
                dpp::component()
                    .set_type(dpp::cot_action_row)
                    .add_component(accept_btn)
                    .add_component(decline_btn)
            );

            bot.message_create(msg);

            nlohmann::json resp = {
                {"success", true},
                {"case_id", case_id},
                {"message", "Ban appeal submitted successfully."}
            };
            send_http_response(client_fd, 200, "application/json", resp.dump());

        } catch (const std::exception& e) {
            send_http_response(client_fd, 400, "application/json", "{\"error\":\"Invalid request body or parameters\"}");
        }

        close(client_fd);
        return;
    }

    // Routes: /api/guilds/:guild_id/features
    if (req.path.rfind("/api/guilds/", 0) == 0 && req.path.find("/features") != std::string::npos) {
        size_t start = 12; // length of "/api/guilds/"
        size_t end = req.path.find("/features", start);
        std::string guild_id_str = req.path.substr(start, end - start);
        dpp::snowflake guild_id(guild_id_str);

        std::string token = req.get_token();
        std::string user_id = authenticate_request_token(token);

        if (user_id.empty()) {
            send_http_response(client_fd, 401, "application/json", "{\"error\":\"Unauthorized\"}");
            close(client_fd);
            return;
        }

        if (!check_user_guild_permission(user_id, guild_id)) {
            send_http_response(client_fd, 403, "application/json", "{\"error\":\"Forbidden: Manage Server permission required\"}");
            close(client_fd);
            return;
        }

        if (req.method == "GET") {
            std::optional<GuildSettings> gs;
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                init_guild(guild_id, db);
                gs = get_guild_settings(guild_id, db);
            }

            nlohmann::json features = {
                {"captcha",    gs ? gs->feat_captcha    : false},
                {"chat",       gs ? gs->feat_chat       : false},
                {"github",     gs ? gs->feat_github     : false},
                {"moderation", gs ? gs->feat_moderation : false},
                {"phone",      gs ? gs->feat_phone      : false},
                {"automod",    gs ? gs->feat_automod    : false}
            };

            nlohmann::json logs = {
                {"modlog_channel",   gs ? gs->modlog_channel.str()   : "0"},
                {"chatlog_channel",  gs ? gs->chatlog_channel.str()  : "0"},
                {"otherlog_channel", gs ? gs->otherlog_channel.str() : "0"}
            };

            nlohmann::json resp = {
                {"guild_id", std::to_string(guild_id)},
                {"features", features},
                {"logs", logs}
            };
            send_http_response(client_fd, 200, "application/json", resp.dump());

        } else if (req.method == "POST") {
            try {
                auto body_j = nlohmann::json::parse(req.body);
                {
                    std::lock_guard<std::mutex> lock(db_mutex);
                    init_guild(guild_id, db);

                    if (body_j.contains("feature") && body_j.contains("enabled")) {
                        std::string feat = body_j["feature"].get<std::string>();
                        bool enabled = body_j["enabled"].get<bool>();
                        set_feature(guild_id, feat, enabled, db);
                    } else if (body_j.contains("features") && body_j["features"].is_object()) {
                        for (auto& [feat, val] : body_j["features"].items()) {
                            if (val.is_boolean()) {
                                set_feature(guild_id, feat, val.get<bool>(), db);
                            }
                        }
                    }
                    if (body_j.contains("logs") && body_j["logs"].is_object()) {
                        for (auto& [cat, val] : body_j["logs"].items()) {
                            if (val.is_string()) {
                                dpp::snowflake cid(val.get<std::string>());
                                set_log_channel(guild_id, cat, cid, db);
                            }
                        }
                    }
                }

                // Return updated state
                std::optional<GuildSettings> gs;
                {
                    std::lock_guard<std::mutex> lock(db_mutex);
                    gs = get_guild_settings(guild_id, db);
                }

                nlohmann::json features = {
                    {"captcha",    gs ? gs->feat_captcha    : false},
                    {"chat",       gs ? gs->feat_chat       : false},
                    {"github",     gs ? gs->feat_github     : false},
                    {"moderation", gs ? gs->feat_moderation : false},
                    {"phone",      gs ? gs->feat_phone      : false},
                    {"automod",    gs ? gs->feat_automod    : false}
                };

                nlohmann::json logs = {
                    {"modlog_channel",   gs ? gs->modlog_channel.str()   : "0"},
                    {"chatlog_channel",  gs ? gs->chatlog_channel.str()  : "0"},
                    {"otherlog_channel", gs ? gs->otherlog_channel.str() : "0"}
                };

                nlohmann::json resp = {
                    {"success", true},
                    {"guild_id", std::to_string(guild_id)},
                    {"features", features},
                    {"logs", logs}
                };
                send_http_response(client_fd, 200, "application/json", resp.dump());

            } catch (const std::exception& e) {
                send_http_response(client_fd, 400, "application/json", "{\"error\":\"Invalid JSON body\"}");
            }
        } else {
            send_http_response(client_fd, 405, "application/json", "{\"error\":\"Method Not Allowed\"}");
        }

        close(client_fd);
        return;
    }

    send_http_response(client_fd, 404, "application/json", "{\"error\":\"Not Found\"}");
    close(client_fd);
}

//  API Server Listener Thread 

void start_api_server(dpp::cluster& bot, Database& db, std::mutex& db_mutex) {
    if (s_api_running) return;

    int port = 80;
    const char* port_env = std::getenv("API_PORT");
    if (port_env) port = std::atoi(port_env);

    s_server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s_server_fd < 0) {
        Log::Error("Failed to create API socket");
        return;
    }

    int opt = 1;
    setsockopt(s_server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(port);

    if (bind(s_server_fd, (struct sockaddr*)&address, sizeof(address)) < 0) {
        Log::Error("Failed to bind API socket on port {}", port);
        close(s_server_fd);
        s_server_fd = -1;
        return;
    }

    if (listen(s_server_fd, 10) < 0) {
        Log::Error("Failed to listen on API socket");
        close(s_server_fd);
        s_server_fd = -1;
        return;
    }

    s_api_running = true;
    Log::Info("Dashboard API server started on port {}", port);

    s_api_thread = std::thread([&bot, &db, &db_mutex, port]() {
        while (s_api_running) {
            sockaddr_in client_addr{};
            socklen_t addrlen = sizeof(client_addr);
            int client_fd = accept(s_server_fd, (struct sockaddr*)&client_addr, &addrlen);
            if (client_fd < 0) {
                if (!s_api_running) break;
                continue;
            }
            std::thread([client_fd, &bot, &db, &db_mutex]() {
                handle_client_connection(client_fd, bot, db, db_mutex);
            }).detach();
        }
    });
}

void stop_api_server() {
    if (!s_api_running) return;
    s_api_running = false;
    if (s_server_fd >= 0) {
        close(s_server_fd);
        s_server_fd = -1;
    }
    if (s_api_thread.joinable()) {
        s_api_thread.join();
    }
    Log::Info("Dashboard API server stopped");
}
