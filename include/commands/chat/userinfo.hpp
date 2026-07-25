#pragma once
#include "../../handler.hpp"
#include "integrations/database.hpp"
#include <dpp/dpp.h>
#include <ctime>
#include <string>

extern SQLite::Database& get_db();

inline Command create_userinfo_command() {
    return Command{
        .name = "userinfo",
        .description = "Display information about a user",
        .parameters = {
            {"user", {dpp::co_user, "User to inspect (defaults to self)", false}}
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
            std::string nickname;

            if (user_provided) {
                auto member_it = event.command.resolved.members.find(target_id);
                auto user_it   = event.command.resolved.users.find(target_id);

                if (user_it != event.command.resolved.users.end()) {
                    username = user_it->second.format_username();
                    avatar_url = user_it->second.get_avatar_url();
                } else {
                    username = std::to_string(target_id);
                }

                if (member_it != event.command.resolved.members.end() && !member_it->second.get_nickname().empty()) {
                    nickname = member_it->second.get_nickname();
                }
            } else {
                username = event.command.usr.format_username();
                avatar_url = event.command.usr.get_avatar_url();
                nickname = event.command.member.get_nickname();
            }

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("User Information — " + username)
                .add_field("Username", username, true)
                .add_field("User ID", std::to_string(target_id), true);

            if (!nickname.empty()) {
                embed.add_field("Nickname", nickname, true);
            }

            embed.set_footer(
                dpp::embed_footer()
                    .set_text("Wenlock User Info")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            ).set_timestamp(time(0));

            if (!avatar_url.empty()) {
                embed.set_thumbnail(avatar_url);
            }

            event.reply(dpp::message(event.command.channel_id, embed));
        }
    };
}
