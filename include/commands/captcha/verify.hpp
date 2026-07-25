#pragma once
#include "../../handler.hpp"
#include "../../integrations/database.hpp"
#include <dpp/dpp.h>
#include <dpp/json.h>
#include <mutex>

inline Command create_captcha_verify_command(SQLite::Database& db, std::mutex& db_mutex) {
    return Command{
        .name = "verify",
        .description = "Get your personal CAPTCHA link and verify access",
        .parameters = {},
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

            // Fetch config under lock — quick read, released immediately
            CaptchaConfig config;
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                config = get_captcha_config(event.command.guild_id, db);
            }

            if (config.channel_id == 0) {
                event.reply(dpp::message(
                    "❌ Captcha hasn't been configured yet. "
                    "An admin must run `/linkcaptcha` first."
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
            std::string url = "http://wenlock2-server:8080/create-session/" + user_id_str;

            event.owner->request(url, dpp::m_post, [event](const dpp::http_request_completion_t& res) {
                if (res.status != 200) {
                    event.reply(dpp::message(
                        "❌ Error connecting to server."
                    ).set_flags(dpp::m_ephemeral));
                    return;
                }

                auto json_data = nlohmann::json::parse(res.body);
                std::string captcha_url = json_data["url"];

                dpp::message msg;
                msg.set_content("🔗 **CAPTCHA Verification**\nComplete your CAPTCHA using the link below, then click the **Check** button to unlock server access:\n" + captcha_url);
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
            });
        }
    };
}