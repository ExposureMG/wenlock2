#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern Database& get_db();

inline Command create_warn_command() {
    return Command{
        .name = "warn",
        .description = "Issue a warning to a member",
        .parameters = {
            {"user",   {dpp::co_user,   "The member to warn",   true}},
            {"reason", {dpp::co_string, "Reason for the warning", true}}
        },
        .default_permissions = dpp::p_moderate_members,
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            auto perms = event.command.get_resolved_permission(event.command.usr.id);
            if (!perms.can(dpp::p_moderate_members) && !perms.can(dpp::p_kick_members) &&
                !perms.can(dpp::p_ban_members) && !perms.can(dpp::p_administrator)) {
                event.reply(dpp::message("❌ You need Moderation permissions to use `/warn`.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = std::get<dpp::snowflake>(event.get_parameter("user"));

            std::string reason;
            try {
                reason = std::get<std::string>(event.get_parameter("reason"));
            } catch (...) {
                event.reply("Please provide a reason for the warning.");
                return;
            }

            if (reason.empty()) {
                event.reply("Warning reason cannot be empty.");
                return;
            }

            event.thinking();

            event.owner->user_get(target_id, [event, target_id, reason](const dpp::confirmation_callback_t& cb) {
                std::string display_name = std::to_string(target_id);
                std::string avatar_url;

                if (!cb.is_error()) {
                    const auto& u = std::get<dpp::user_identified>(cb.value);
                    display_name = u.format_username();
                    avatar_url   = u.get_avatar_url();
                }

                dpp::message dm_msg;
                dpp::embed dm_embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title("You have received a warning")
                    .set_description("You were warned in **" + event.command.guild_id.str() + "**.")
                    .add_field("Reason", reason, false)
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Moderation")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                dm_msg.add_embed(dm_embed);

                event.owner->direct_message_create(target_id, dm_msg, [](const dpp::confirmation_callback_t&) {});

                auto& db = get_db();
                int64_t case_id = add_mod_case(
                    event.command.guild_id,
                    "warn",
                    target_id,
                    event.command.usr.id,
                    reason,
                    "",
                    db
                );

                dpp::snowflake log_channel = get_log_channel(event.command.guild_id, "modlogs", db);
                if (log_channel != 0) {
                    dpp::embed log_embed = dpp::embed()
                        .set_color(dpp::colors::yellow)
                        .set_title("Member Warned (Case #" + std::to_string(case_id) + ")")
                        .set_description("**Target:** <@" + target_id.str() + ">\n"
                                         "**Moderator:** <@" + event.command.usr.id.str() + ">\n"
                                         "**Reason:** " + reason)
                        .set_footer(
                            dpp::embed_footer()
                            .set_text("Wenlock Modlogs")
                            .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                        )
                        .set_timestamp(time(0));
                    event.owner->message_create(dpp::message(log_channel, log_embed));
                }

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title("Member Warned")
                    .set_description("**" + display_name + "** has been issued a warning (Case **#" + std::to_string(case_id) + "**).")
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
            });
        }
    };
}
