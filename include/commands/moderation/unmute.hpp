#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern Database& get_db();

inline Command create_unmute_command() {
    return Command{
        .name = "unmute",
        .description = "Remove timeout (unmute) from a member",
        .parameters = {
            {"user",   {dpp::co_user,   "The member to unmute",  true}},
            {"reason", {dpp::co_string, "Reason for the unmute", false}}
        },
        .default_permissions = dpp::p_moderate_members,
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            auto perms = event.command.get_resolved_permission(event.command.usr.id);
            if (!perms.can(dpp::p_moderate_members) && !perms.can(dpp::p_administrator)) {
                event.reply(dpp::message("❌ You need **Timeout Members** permission to use `/unmute`.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = std::get<dpp::snowflake>(event.get_parameter("user"));

            std::string reason = "No reason provided";
            try {
                reason = std::get<std::string>(event.get_parameter("reason"));
            } catch (...) {}

            event.thinking();

            event.owner->user_get(target_id, [event, target_id, reason](const dpp::confirmation_callback_t& cb) {
                std::string display_name = std::to_string(target_id);
                std::string avatar_url;

                if (!cb.is_error()) {
                    const auto& u = std::get<dpp::user_identified>(cb.value);
                    display_name = u.format_username();
                    avatar_url   = u.get_avatar_url();
                }

                dpp::guild_member target_member;
                target_member.user_id = target_id;
                target_member.guild_id = event.command.guild_id;
                target_member.communication_disabled_until = 0;

                event.owner->guild_edit_member(
                    target_member,
                    [event, target_id, display_name, avatar_url, reason](const dpp::confirmation_callback_t& edit_cb) {
                        if (edit_cb.is_error()) {
                            dpp::embed embed = dpp::embed()
                                .set_color(dpp::colors::red)
                                .set_title("Unmute Failed")
                                .set_description("Could not unmute **" + display_name + "**.\n> " + edit_cb.get_error().message)
                                .set_footer(
                                    dpp::embed_footer()
                                    .set_text("Wenlock Moderation")
                                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                                )
                                .set_timestamp(time(0));
                            event.edit_original_response(dpp::message(event.command.channel_id, embed));
                            return;
                        }

                        int64_t case_id = add_mod_case(event.command.guild_id, "unmute", target_id, event.command.usr.id, reason, "", get_db());

                        dpp::embed embed = dpp::embed()
                            .set_color(dpp::colors::green)
                            .set_title("Member Unmuted" + (case_id > 0 ? (" (Case #" + std::to_string(case_id) + ")") : ""))
                            .set_description("**" + display_name + "** is no longer timed out.")
                            .add_field("Reason", reason, false)
                            .set_footer(
                                dpp::embed_footer()
                                .set_text("Case #" + std::to_string(case_id) + " • Wenlock Moderation")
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
