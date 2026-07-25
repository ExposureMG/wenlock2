#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern SQLite::Database& get_db();

inline Command create_enable_command() {
    return Command{
        .name = "enable",
        .description = "Enable a feature for this server",
        .parameters = {
            {"feature", {dpp::co_string, "Feature to enable: captcha, chat, github, moderation, phone", true}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            std::string feature;
            try {
                feature = std::get<std::string>(event.get_parameter("feature"));
            } catch (...) {
                event.reply("Please specify a feature to enable.");
                return;
            }

            // Normalise to lowercase
            for (auto& c : feature) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            static const std::vector<std::string> valid = {
                "captcha", "chat", "github", "moderation", "phone", "automod"
            };
            bool recognised = false;
            for (const auto& v : valid) {
                if (v == feature) { recognised = true; break; }
            }

            if (!recognised) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Unknown Feature")
                    .set_description("**" + feature + "** is not a valid feature.\n"
                                     "Valid features: `captcha`, `chat`, `github`, `moderation`, `phone`, `automod`")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.reply(dpp::message(event.command.channel_id, embed));
                return;
            }

            event.thinking();

            auto& db = get_db();

            // Ensure the guild row exists before touching feature flags
            init_guild(event.command.guild_id, db);

            bool already = get_feature(event.command.guild_id, feature, db);
            if (already) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title("Already Enabled")
                    .set_description("The **" + feature + "** feature is already enabled for this server.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            set_feature(event.command.guild_id, feature, true, db);

            // Deregister and re-sync guild commands for this server
            auto delete_callback = [event, feature](const dpp::confirmation_callback_t& cb) {
                if (cb.is_error()) {
                    double retry_after = static_cast<double>(cb.http_info.ratelimit_retry_after);
                    if (retry_after <= 0.0) retry_after = 20.0;

                    event.owner->start_timer([event, feature](dpp::timer th) {
                        event.owner->stop_timer(th);
                        event.owner->guild_bulk_command_delete(event.command.guild_id);
                    }, static_cast<uint64_t>(std::ceil(retry_after)));
                }

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::green)
                    .set_title("Feature Enabled")
                    .set_description("The **" + feature + "** feature has been enabled and guild commands updated.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
            };

            event.owner->guild_bulk_command_delete(event.command.guild_id, delete_callback);
        }
    };
}
