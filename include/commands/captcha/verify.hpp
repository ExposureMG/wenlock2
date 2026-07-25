#pragma once
#include "../../handler.hpp"
#include "../../integrations/database.hpp"
#include <dpp/dpp.h>
#include <mutex>

inline Command create_captcha_verify_command(Database& db, std::mutex& db_mutex) {
    return Command{
        .name = "verify",
        .description = "Get your personal CAPTCHA verification link",
        .parameters = {},
        .handler = [&db, &db_mutex](const dpp::slashcommand_t& event) {
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                if (!get_feature(event.command.guild_id, "captcha", db)) {
                    event.reply(dpp::message(
                        "❌ The **captcha** feature is disabled on this server."
                    ).set_flags(dpp::m_ephemeral));
                    return;
                }
            }

            CaptchaConfig config;
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                config = get_captcha_config(event.command.guild_id, db);
            }

            if (config.channel_id == 0) {
                event.reply(dpp::message(
                    "❌ Captcha hasn't been configured yet. "
                    "An admin must run `/setup sub:captcha` first."
                ).set_flags(dpp::m_ephemeral));
                return;
            }

            if (event.command.channel_id != config.channel_id) {
                event.reply(dpp::message(
                    "❌ Please use <#" + std::to_string(config.channel_id) + "> to verify."
                ).set_flags(dpp::m_ephemeral));
                return;
            }

            std::string user_id_str = std::to_string(event.command.usr.id);
            std::string captcha_url = "https://wenlock.zapto.org/verify/" + user_id_str;

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("🔗 CAPTCHA Verification")
                .set_description("Complete your CAPTCHA & Discord authentication using the link below, then click the **Check** button to unlock server access:\n\n[Click Here to Verify](" + captcha_url + ")")
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock Verification System")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            dpp::message msg(event.command.channel_id, embed);
            msg.set_flags(dpp::m_ephemeral);

            dpp::component check_button;
            check_button.set_type(dpp::cot_button)
                        .set_label("Check")
                        .set_style(dpp::cos_success)
                        .set_id("verify_check_button");

            msg.add_component(
                dpp::component()
                    .set_type(dpp::cot_action_row)
                    .add_component(check_button)
            );

            event.reply(msg);
        }
    };
}