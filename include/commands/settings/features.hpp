#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern SQLite::Database& get_db();

inline Command create_features_command() {
    return Command{
        .name = "features",
        .description = "Show which features are enabled for this server",
        .parameters = {},
        .handler = [](const dpp::slashcommand_t& event) {
            event.thinking();

            auto& db = get_db();

            // Ensure the guild row exists so we always get a result
            init_guild(event.command.guild_id, db);

            auto settings = get_guild_settings(event.command.guild_id, db);
            if (!settings.has_value()) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Settings Unavailable")
                    .set_description("Could not load settings for this server.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            const auto& gs = settings.value();

            // Helper: enabled/disabled label with emoji
            auto flag = [](bool enabled) -> std::string {
                return enabled ? ":green_circle: Enabled" : ":red_circle: Disabled";
            };
            auto log_flag = [&gs](int bit) -> std::string {
                return has_log_flag(gs.log_flags, bit) ? ":green_circle: On" : ":red_circle: Off";
            };

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("Server Features")
                .set_description("Feature status for this server. "
                                 "Use `/enable` or `/disable` to change features, "
                                 "and `/log` to configure logging.")
                .add_field("Captcha",    flag(gs.feat_captcha),    true)
                .add_field("Chat",       flag(gs.feat_chat),       true)
                .add_field("GitHub",     flag(gs.feat_github),     true)
                .add_field("Moderation", flag(gs.feat_moderation), true)
                .add_field("Phone",      flag(gs.feat_phone),      true)
                .add_field("Automod",    flag(gs.feat_automod),    true)
                // Blank inline field to start the log section on a new row (Discord 3-col grid)
                .add_field("\u200b", "\u200b", true)
                .add_field("── Logging ──", "", false)
                .add_field("Modlogs",   log_flag(LOG_FLAG_MODLOGS),   true)
                .add_field("Chatlogs",  log_flag(LOG_FLAG_CHATLOGS),  true)
                .add_field("Otherlogs", log_flag(LOG_FLAG_OTHERLOGS), true)
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock Settings")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            event.edit_original_response(dpp::message(event.command.channel_id, embed));
        }
    };
}
