#include "commands/ping.hpp"
#include "commands/chat/status.hpp"
#include "commands/chat/serverinfo.hpp"
#include "commands/chat/userinfo.hpp"
#include "commands/chat/avatar.hpp"
#include "commands/phonedb/phonesearch.hpp"
#include "commands/phonedb/phoneinfo.hpp"
#include "commands/captcha/linkcaptcha.hpp"
#include "commands/captcha/verify.hpp"
#include "commands/moderation/ban.hpp"
#include "commands/moderation/kick.hpp"
#include "commands/moderation/mute.hpp"
#include "commands/moderation/warn.hpp"
#include "commands/moderation/case.hpp"
#include "commands/moderation/role.hpp"
#include "commands/settings/enable.hpp"
#include "commands/settings/disable.hpp"
#include "commands/settings/features.hpp"
#include "commands/settings/log.hpp"
#include "events.hpp"
#include "handler.hpp"
#include "api.hpp"
#include "integrations/database.hpp"
#include "log.hpp"
#include <cstdlib>
#include <cstring>
#include <dotenv.hpp>
#include <dpp/dpp.h>
#include <mutex>

//  Shared database instance 
// Resolved by commands that declare: extern Database& get_db();
static Database* g_db = nullptr;
std::mutex       g_db_mutex;

Database& get_db() {
    return *g_db;
}

//  Arg parser 
enum class RunMode { Normal, Register, Clear };

static RunMode parse_args(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--register") == 0) return RunMode::Register;
        if (std::strcmp(argv[i], "--clear")    == 0) return RunMode::Clear;
    }
    return RunMode::Normal;
}

//  Command registration 
static void add_all_commands(CommandManager& mgr, Database& db,
                             std::mutex& db_mutex) {
    // Core / misc
    mgr.add_command(create_ping_command());
    mgr.add_command(create_status_command());
    mgr.add_command(create_serverinfo_command());
    mgr.add_command(create_userinfo_command());
    mgr.add_command(create_avatar_command());

    // PhoneDB
    mgr.add_command(create_phone_search_command());
    mgr.add_command(create_phone_info_command());

    // Captcha
    mgr.add_command(create_linkcaptcha_command(db, db_mutex));
    mgr.add_command(create_captcha_verify_command(db, db_mutex));

    // Moderation
    mgr.add_command(create_ban_command());
    mgr.add_command(create_kick_command());
    mgr.add_command(create_mute_command());
    mgr.add_command(create_warn_command());
    mgr.add_command(create_case_command());
    mgr.add_command(create_role_command());

    // Settings
    mgr.add_command(create_enable_command());
    mgr.add_command(create_disable_command());
    mgr.add_command(create_features_command());
    mgr.add_command(create_log_command());
}

//  Clear mode callbacks 
static void on_guild_clear_complete(const dpp::confirmation_callback_t& cb) {
    if (cb.is_error()) {
        Log::Error("Failed to clear guild commands: {}", cb.get_error().message);
    } else {
        Log::Info("Guild commands cleared.");
    }
    Log::Info("Done. Exiting.");
    std::exit(0);
}

static void on_global_clear_complete(const dpp::confirmation_callback_t& cb) {
    if (cb.is_error()) {
        Log::Error("Failed to clear global commands: {}", cb.get_error().message);
    } else {
        Log::Info("Global commands cleared.");
    }

    std::string guild_str = dotenv::getenv("GUILD_ID");
    if (!guild_str.empty()) {
        dpp::snowflake guild_id(guild_str);
        Log::Info("Clearing guild commands for {}...", guild_str);
        dpp::cluster* bot_ptr = const_cast<dpp::cluster*>(cb.bot);
        bot_ptr->guild_bulk_command_delete(guild_id, on_guild_clear_complete);
    } else {
        Log::Info("No GUILD_ID set, skipping guild command clear. Exiting.");
        std::exit(0);
    }
}

static void on_ready_clear(const dpp::ready_t& event) {
    Log::Info("Clearing all global slash commands...");
    event.owner->global_bulk_command_delete(on_global_clear_complete);
}

static void run_clear_mode(dpp::cluster& bot) {
    bot.on_ready(on_ready_clear);
    bot.start(dpp::st_wait);
}

//  Register mode handler 
static void run_register_mode(dpp::cluster& bot, CommandManager& cmd_manager) {
    bot.on_ready([&bot, &cmd_manager](const dpp::ready_t&) {
        Log::Info("Bulk-registering all slash commands globally...");
        cmd_manager.register_commands(bot, 0, [&bot, &cmd_manager](const dpp::confirmation_callback_t& cb) {
            if (cb.is_error()) {
                Log::Error("Global command registration failed: {}", cb.get_error().message);
            }

            std::string guild_str = dotenv::getenv("GUILD_ID");
            if (!guild_str.empty()) {
                dpp::snowflake guild_id(guild_str);
                Log::Info("Bulk-registering slash commands for guild {}...", guild_str);
                cmd_manager.register_commands(bot, guild_id, [](const dpp::confirmation_callback_t& g_cb) {
                    if (g_cb.is_error()) {
                        Log::Error("Guild command registration failed: {}", g_cb.get_error().message);
                    }
                    Log::Info("Done. Exiting.");
                    std::exit(0);
                });
            } else {
                Log::Info("No GUILD_ID set, skipping guild command registration. Exiting.");
                std::exit(0);
            }
        });
    });

    bot.start(dpp::st_wait);
}

// ═════════════════════════════════════════════════════════════════════════════
int main(int argc, char* argv[]) {
    std::setvbuf(stdout, NULL, _IONBF, 0);
    std::setvbuf(stderr, NULL, _IONBF, 0);
    Log::Init();
    dotenv::init();

    RunMode mode = parse_args(argc, argv);

    Database db = init_database();
    create_tables(db);
    g_db = &db;

    dpp::cluster bot(dotenv::getenv("TOKEN"), dpp::i_default_intents | dpp::i_message_content);
    bot.on_log([](const dpp::log_t& event) {
        switch (event.severity) {
            case dpp::ll_trace:
                Log::Trace("{}", event.message);
                break;
            case dpp::ll_debug:
                Log::Debug("{}", event.message);
                break;
            case dpp::ll_info:
                Log::Info("{}", event.message);
                break;
            case dpp::ll_warning:
                Log::Warn("{}", event.message);
                break;
            case dpp::ll_error:
                Log::Error("{}", event.message);
                break;
            case dpp::ll_critical:
            default:
                Log::Critical("{}", event.message);
                break;
        }
    });

    CommandManager cmd_manager;
    add_all_commands(cmd_manager, db, g_db_mutex);

    //  --clear : deregister all slash commands and exit 
    if (mode == RunMode::Clear) {
        run_clear_mode(bot);
        return 0;
    }

    //  --register : register all commands globally and exit 
    if (mode == RunMode::Register) {
        run_register_mode(bot, cmd_manager);
        return 0;
    }

    //  Normal mode : wire up all event listeners and run 
    register_events(bot, cmd_manager, g_db_mutex);

    start_api_server(bot, db, g_db_mutex);

    bot.start(dpp::st_wait);
    return 0;
}