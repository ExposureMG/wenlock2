#pragma once
#include "../../handler.hpp"
#include "integrations/database.hpp"
#include <ctime>
#include <dpp/dpp.h>
#include <dpp/version.h>
#include <sstream>
#include <string>

extern SQLite::Database& get_db();

// Track bot startup time
static const std::time_t BOT_START_TIME = std::time(nullptr);

inline Command create_status_command() {
    return Command{
        .name = "status",
        .description = "Display bot info, uptime, and status statistics",
        .parameters = {},
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "chat", get_db())) {
                event.reply(dpp::message("❌ The **chat** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            std::time_t now = std::time(nullptr);
            double uptime_seconds = std::difftime(now, BOT_START_TIME);

            int days = static_cast<int>(uptime_seconds) / 86400;
            int hours = (static_cast<int>(uptime_seconds) % 86400) / 3600;
            int minutes = (static_cast<int>(uptime_seconds) % 3600) / 60;
            int seconds = static_cast<int>(uptime_seconds) % 60;

            std::stringstream uptime_ss;
            if (days > 0) uptime_ss << days << "d ";
            if (hours > 0 || days > 0) uptime_ss << hours << "h ";
            if (minutes > 0 || hours > 0 || days > 0) uptime_ss << minutes << "m ";
            uptime_ss << seconds << "s";

            dpp::cluster* bot = event.owner;
            std::string bot_name = bot->me.format_username();
            std::string avatar_url = bot->me.get_avatar_url();

            // Guild count
            size_t guild_count = dpp::get_guild_cache()->count();

            // Ping
            double rest_ping_ms = bot->rest_ping * 1000.0;

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("🤖 " + bot_name + " — Status & Stats")
                .set_thumbnail(avatar_url)
                .add_field("Bot Name", bot_name, true)
                .add_field("Server Count", std::to_string(guild_count), true)
                .add_field("Uptime", uptime_ss.str(), true)
                .add_field("DPP Version", DPP_VERSION_TEXT, true)
                .add_field("REST Ping", std::to_string(static_cast<int>(rest_ping_ms)) + " ms", true)
                .set_footer(
                    dpp::embed_footer()
                        .set_text("Wenlock Status")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            event.reply(dpp::message(event.command.channel_id, embed));
        }
    };
}
