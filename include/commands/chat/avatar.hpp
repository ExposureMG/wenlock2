#pragma once
#include "../../handler.hpp"
#include "integrations/database.hpp"
#include <dpp/dpp.h>
#include <ctime>
#include <string>

extern SQLite::Database& get_db();

inline Command create_avatar_command() {
    return Command{
        .name = "av",
        .description = "Display a user's avatar",
        .parameters = {
            {"user", {dpp::co_user, "User whose avatar to display (defaults to self)", false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "chat", get_db())) {
                event.reply(dpp::message("❌ The **chat** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = event.command.usr.id;
            bool user_provided = false;

            try {
                target_id = std::get<dpp::snowflake>(event.get_parameter("user"));
                user_provided = true;
            } catch (...) {}

            std::string username;
            std::string avatar_url;

            if (user_provided) {
                auto user_it = event.command.resolved.users.find(target_id);
                if (user_it != event.command.resolved.users.end()) {
                    username = user_it->second.format_username();
                    avatar_url = user_it->second.get_avatar_url();
                } else {
                    username = std::to_string(target_id);
                }
            } else {
                username = event.command.usr.format_username();
                avatar_url = event.command.usr.get_avatar_url();
            }

            if (avatar_url.empty()) {
                event.reply("Could not find an avatar for that user.");
                return;
            }

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title(username + "'s Avatar")
                .set_image(avatar_url)
                .set_footer(
                    dpp::embed_footer()
                        .set_text("Wenlock Avatar")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            event.reply(dpp::message(event.command.channel_id, embed));
        }
    };
}
