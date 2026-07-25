#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern SQLite::Database& get_db();

inline Command create_mute_command() {
    return Command{
        .name = "mute",
        .description = "Timeout (mute) a member",
        .parameters = {
            {"user",     {dpp::co_user,    "The member to mute",                         true}},
            {"duration", {dpp::co_integer, "Timeout duration in minutes (max 40320)",    true}},
            {"reason",   {dpp::co_string,  "Reason for the mute",                        false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = std::get<dpp::snowflake>(event.get_parameter("user"));

            int64_t duration_minutes = 5;
            try {
                duration_minutes = std::get<int64_t>(event.get_parameter("duration"));
                if (duration_minutes < 1)     duration_minutes = 1;
                if (duration_minutes > 40320) duration_minutes = 40320; // Discord max: 28 days
            } catch (...) {}

            std::string reason = "No reason provided";
            try {
                reason = std::get<std::string>(event.get_parameter("reason"));
            } catch (...) {}

            event.thinking();

            event.owner->user_get(target_id, [event, target_id, reason, duration_minutes](const dpp::confirmation_callback_t& cb) {
                std::string display_name = std::to_string(target_id);
                std::string avatar_url;

                if (!cb.is_error()) {
                    const auto& u = std::get<dpp::user_identified>(cb.value);
                    display_name = u.format_username();
                    avatar_url   = u.get_avatar_url();
                }

                // Build a guild_member with communication_disabled_until set
                dpp::guild_member target_member;
                target_member.user_id = target_id;
                target_member.guild_id = event.command.guild_id;
                // Discord timeout: until = now + duration
                target_member.communication_disabled_until = time(0) + (duration_minutes * 60);

                event.owner->guild_edit_member(
                    target_member,
                    [event, display_name, avatar_url, reason, duration_minutes](const dpp::confirmation_callback_t& edit_cb) {
                        if (edit_cb.is_error()) {
                            dpp::embed embed = dpp::embed()
                                .set_color(dpp::colors::red)
                                .set_title("Mute Failed")
                                .set_description("Could not mute **" + display_name + "**.\n> " + edit_cb.get_error().message)
                                .set_footer(
                                    dpp::embed_footer()
                                    .set_text("Wenlock Moderation")
                                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                                )
                                .set_timestamp(time(0));
                            event.edit_original_response(dpp::message(event.command.channel_id, embed));
                            return;
                        }

                        // Format duration for display
                        std::string duration_str;
                        if (duration_minutes >= 1440) {
                            duration_str = std::to_string(duration_minutes / 1440) + " day(s)";
                        } else if (duration_minutes >= 60) {
                            duration_str = std::to_string(duration_minutes / 60) + " hour(s)";
                        } else {
                            duration_str = std::to_string(duration_minutes) + " minute(s)";
                        }

                        dpp::embed embed = dpp::embed()
                            .set_color(dpp::colors::yellow)
                            .set_title("Member Muted")
                            .set_description("**" + display_name + "** has been timed out.")
                            .add_field("Duration", duration_str, true)
                            .add_field("Reason", reason, false)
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
