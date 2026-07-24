#include "commands/ping.hpp"
#include "commands/embedtest.hpp"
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
#include "integrations/database.hpp"
#include "log.hpp"
#include <cstring>
#include <dotenv.hpp>
#include <dpp/dpp.h>
#include <mutex>

// ── Shared database instance ──────────────────────────────────────────────────
// Resolved by commands that declare: extern SQLite::Database& get_db();
static SQLite::Database* g_db = nullptr;
std::mutex               g_db_mutex;

SQLite::Database& get_db() {
    return *g_db;
}

// ── Arg parser ────────────────────────────────────────────────────────────────
enum class RunMode { Normal, Register, Clear };

static RunMode parse_args(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--register") == 0) return RunMode::Register;
        if (std::strcmp(argv[i], "--clear")    == 0) return RunMode::Clear;
    }
    return RunMode::Normal;
}

// ── Command registration ──────────────────────────────────────────────────────
static void add_all_commands(CommandManager& mgr, SQLite::Database& db,
                             std::mutex& db_mutex) {
    // Core / misc
    mgr.add_command(create_ping_command());
    mgr.add_command(create_embed_command());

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

// ═════════════════════════════════════════════════════════════════════════════
int main(int argc, char* argv[]) {
    std::setvbuf(stdout, NULL, _IONBF, 0);
    std::setvbuf(stderr, NULL, _IONBF, 0);
    Log::Init();
    dotenv::init();

    RunMode mode = parse_args(argc, argv);

    SQLite::Database db = init_database();
    create_tables(db);
    g_db = &db;

    dpp::cluster bot(dotenv::getenv("TOKEN"));
    bot.on_log(dpp::utility::cout_logger());

    CommandManager cmd_manager;
    add_all_commands(cmd_manager, db, g_db_mutex);

    // ── --clear : deregister all slash commands and exit ──────────────────────
    if (mode == RunMode::Clear) {
        bot.on_ready([&bot](const dpp::ready_t&) {
            Log::Info("Clearing all global slash commands...");
            bot.global_bulk_command_delete([&bot](const dpp::confirmation_callback_t& cb) {
                if (cb.is_error()) {
                    Log::Error("Failed to clear global commands: " + cb.get_error().message);
                } else {
                    Log::Info("Global commands cleared.");
                }

                std::string guild_str = dotenv::getenv("GUILD_ID");
                if (!guild_str.empty()) {
                    dpp::snowflake guild_id(guild_str);
                    Log::Info("Clearing guild commands for " + guild_str + "...");
                    bot.guild_bulk_command_delete(guild_id,
                        [](const dpp::confirmation_callback_t& cb2) {
                            if (cb2.is_error()) {
                                Log::Error("Failed to clear guild commands: " +
                                           cb2.get_error().message);
                            } else {
                                Log::Info("Guild commands cleared.");
                            }
                            Log::Info("Done. Exiting.");
                            exit(0);
                        });
                } else {
                    Log::Info("No GUILD_ID set, skipping guild command clear. Exiting.");
                    exit(0);
                }
            });
        });

        bot.start(dpp::st_wait);
        return 0;
    }

    // ── --register : register all commands globally and exit ──────────────────
    if (mode == RunMode::Register) {
        bot.on_ready([&bot, &cmd_manager](const dpp::ready_t&) {
            Log::Info("Registering all slash commands globally...");
            cmd_manager.register_commands(bot);
            Log::Info("Commands submitted. Waiting a moment for API confirmation...");
            bot.start_timer([](dpp::timer) {
                Log::Info("Done. Exiting.");
                exit(0);
            }, 3);
        });

        bot.start(dpp::st_wait);
        return 0;
    }

    // ── Normal mode : wire up all event listeners and run ─────────────────────
    register_events(bot, cmd_manager, g_db_mutex);

    bot.start(dpp::st_wait);
    return 0;
}