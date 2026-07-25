#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern SQLite::Database& get_db();

inline Command create_ban_command() {
    return Command{
        .name = "ban",
        .description = "Ban a member from the server",
        .parameters = {
            {"user",   {dpp::co_user,    "The member to ban",                true}},
            {"reason", {dpp::co_string,  "Reason for the ban",               false}},
            {"days",   {dpp::co_integer, "Days of messages to delete (0-7)", false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = std::get<dpp::snowflake>(event.get_parameter("user"));

            std::string reason = "No reason provided";
            try {
                reason = std::get<std::string>(event.get_parameter("reason"));
            } catch (...) {}

            int64_t delete_days = 0;
            try {
                delete_days = std::get<int64_t>(event.get_parameter("days"));
                if (delete_days < 0) delete_days = 0;
                if (delete_days > 7) delete_days = 7;
            } catch (...) {}

            event.thinking();

            event.owner->user_get(target_id, [event, target_id, reason, delete_days](const dpp::confirmation_callback_t& cb) {
                std::string display_name = std::to_string(target_id);
                std::string avatar_url;

                if (!cb.is_error()) {
                    const auto& u = std::get<dpp::user_identified>(cb.value);
                    display_name = u.format_username();
                    avatar_url   = u.get_avatar_url();
                }

                event.owner->guild_ban_add(
                    event.command.guild_id,
                    target_id,
                    static_cast<uint32_t>(delete_days),
                    [event, display_name, avatar_url, reason, delete_days](const dpp::confirmation_callback_t& ban_cb) {
                        if (ban_cb.is_error()) {
                            dpp::embed embed = dpp::embed()
                                .set_color(dpp::colors::red)
                                .set_title("Ban Failed")
                                .set_description("Could not ban **" + display_name + "**.\n> " + ban_cb.get_error().message)
                                .set_footer(
                                    dpp::embed_footer()
                                    .set_text("Wenlock Moderation")
                                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                                )
                                .set_timestamp(time(0));
                            event.edit_original_response(dpp::message(event.command.channel_id, embed));
                            return;
                        }

                        dpp::embed embed = dpp::embed()
                            .set_color(dpp::colors::red)
                            .set_title("Member Banned")
                            .set_description("**" + display_name + "** has been banned from the server.")
                            .add_field("Reason", reason, false)
                            .add_field("Messages Deleted", std::to_string(delete_days) + " day(s)", true)
                            .set_footer(
                                dpp::embed_footer()
                                .set_text("Wenlock Moderation")
                                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                            )
                            .set_timestamp(time(0));

                        if (!avatar_url.empty()) {
                            embed.set_thumbnail(avatar_url);
                        }

                        event.edit_original_response(dpp::message(event.command.channel_id, embed));
                    }
                );
            });
        }
    };
}
