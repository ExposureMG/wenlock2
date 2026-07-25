#pragma once
#include "../../handler.hpp"
#include "../../integrations/database.hpp"
#include <dpp/dpp.h>
#include <mutex>

inline Command create_linkcaptcha_command(SQLite::Database& db, std::mutex& db_mutex) {
    return Command{
        .name = "linkcaptcha",
        .description = "Set the captcha verification channel and role for this server",
        .parameters = {
            {"channel", {dpp::co_channel, "The channel to restrict verification to", true}},
            {"role",    {dpp::co_role,    "The role to grant users on successful verification", true}}
        },
        .handler = [&db, &db_mutex](const dpp::slashcommand_t& event) {
            // Feature flag check
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                if (!get_feature(event.command.guild_id, "captcha", db)) {
                    event.reply(dpp::message(
                        "❌ The **captcha** feature is disabled on this server."
                    ).set_flags(dpp::m_ephemeral));
                    return;
                }
            }

            // Require Manage Server permission
            if (!event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_manage_guild)) {
                event.reply(dpp::message(
                    "❌ You need the **Manage Server** permission to use this command."
                ).set_flags(dpp::m_ephemeral));
                return;
            }

            auto channel_id = std::get<dpp::snowflake>(event.get_parameter("channel"));
            auto role_id    = std::get<dpp::snowflake>(event.get_parameter("role"));

            // Acknowledge interaction first as sending message to chosen channel is async
            event.thinking(true);

            // Construct embed for the verification channel
            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("🔒 Server Verification")
                .set_description(
                    "Welcome! To access the server, click the **Verify** button below to complete your CAPTCHA verification."
                )
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock Verification System")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            dpp::message msg(channel_id, embed);

            // Add action row with the Verify button
            msg.add_component(
                dpp::component().add_component(
                    dpp::component()
                        .set_label("Verify")
                        .set_type(dpp::cot_button)
                        .set_style(dpp::cos_success)
                        .set_id("start_verify_button")
                )
            );

            event.owner->message_create(msg, [event, channel_id, role_id, &db, &db_mutex](const dpp::confirmation_callback_t& confirmation) {
                if (confirmation.is_error()) {
                    event.edit_original_response(dpp::message("❌ Failed to send verification embed to the specified channel. Check bot permissions."));
                    return;
                }

                dpp::message created_msg = std::get<dpp::message>(confirmation.value);
                dpp::snowflake message_id = created_msg.id;

                {
                    std::lock_guard<std::mutex> lock(db_mutex);
                    set_captcha_config(event.command.guild_id, channel_id, role_id, message_id, db);
                }

                event.edit_original_response(dpp::message(
                    "✅ Verification setup complete!\n"
                    "• Channel: <#" + std::to_string(channel_id) + ">\n"
                    "• Role: <@&" + std::to_string(role_id) + ">\n"
                    "• Instruction embed with Verify button posted and registered."
                ));
            });
        }
    };
}
