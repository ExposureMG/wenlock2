#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern Database& get_db();

inline Command create_unban_command() {
    return Command{
        .name = "unban",
        .description = "Unban a user from the server",
        .parameters = {
            {"user_id", {dpp::co_string, "The user ID to unban", true}},
            {"reason",  {dpp::co_string, "Reason for the unban", false}}
        },
        .default_permissions = dpp::p_ban_members,
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            auto perms = event.command.get_resolved_permission(event.command.usr.id);
            if (!perms.can(dpp::p_ban_members) && !perms.can(dpp::p_administrator)) {
                event.reply(dpp::message("❌ You need **Ban Members** permission to use `/unban`.").set_flags(dpp::m_ephemeral));
                return;
            }

            std::string user_id_str;
            try {
                user_id_str = std::get<std::string>(event.get_parameter("user_id"));
            } catch (...) {
                event.reply("Please provide a valid user ID.");
                return;
            }

            dpp::snowflake target_id(user_id_str);
            if (target_id == 0) {
                event.reply("Invalid user ID format.");
                return;
            }

            std::string reason = "No reason provided";
            try {
                reason = std::get<std::string>(event.get_parameter("reason"));
            } catch (...) {}

            event.thinking();

            event.owner->guild_ban_delete(
                event.command.guild_id,
                target_id,
                [event, target_id, reason](const dpp::confirmation_callback_t& cb) {
                    if (cb.is_error()) {
                        dpp::embed embed = dpp::embed()
                            .set_color(dpp::colors::red)
                            .set_title("Unban Failed")
                            .set_description("Could not unban user `" + target_id.str() + "`.\n> " + cb.get_error().message)
                            .set_footer(
                                dpp::embed_footer()
                                .set_text("Wenlock Moderation")
                                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                            )
                            .set_timestamp(time(0));
                        event.edit_original_response(dpp::message(event.command.channel_id, embed));
                        return;
                    }

                    int64_t case_id = add_mod_case(event.command.guild_id, "unban", target_id, event.command.usr.id, reason, "", get_db());

                    dpp::embed embed = dpp::embed()
                        .set_color(dpp::colors::green)
                        .set_title("User Unbanned" + (case_id > 0 ? (" (Case #" + std::to_string(case_id) + ")") : ""))
                        .set_description("User `<@" + target_id.str() + ">` has been unbanned.")
                        .add_field("Reason", reason, false)
                        .set_footer(
                            dpp::embed_footer()
                            .set_text("Case #" + std::to_string(case_id) + " • Wenlock Moderation")
                            .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                        )
                        .set_timestamp(time(0));

                    event.edit_original_response(dpp::message(event.command.channel_id, embed));
                }
            );
        }
    };
}
