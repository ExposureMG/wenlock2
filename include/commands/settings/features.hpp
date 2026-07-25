#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>

extern Database& get_db();

inline Command create_features_command() {
    return Command{
        .name = "features",
        .description = "View, enable, or disable server features",
        .parameters = {
            {"action",  {dpp::co_string, "\"enable\", \"disable\", or leave empty for status", false}},
            {"feature", {dpp::co_string, "Feature name: captcha, chat, github, moderation, phone, automod", false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            std::string action, feature;
            try {
                action = std::get<std::string>(event.get_parameter("action"));
                for (auto& c : action) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            try {
                feature = std::get<std::string>(event.get_parameter("feature"));
                for (auto& c : feature) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            static const std::vector<std::string> valid_features = {
                "captcha", "chat", "github", "moderation", "phone", "automod"
            };

            // If action was passed as a feature name directly
            if (feature.empty() && !action.empty() && action != "enable" && action != "disable" && action != "status") {
                for (const auto& v : valid_features) {
                    if (v == action) {
                        feature = action;
                        action = "enable";
                        break;
                    }
                }
            }

            // 1. Show Status if no action/feature or action == "status"
            if ((action.empty() || action == "status") && feature.empty()) {
                event.thinking();
                auto& db = get_db();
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

                auto flag = [](bool enabled) -> std::string {
                    return enabled ? ":green_circle: Enabled" : ":red_circle: Disabled";
                };
                auto log_chan = [](dpp::snowflake cid) -> std::string {
                    return cid != 0 ? ":green_circle: <#" + cid.str() + ">" : ":red_circle: Disabled";
                };

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::sti_blue)
                    .set_title("Server Features")
                    .set_description("Feature status for this server. "
                                     "Use `/features action:enable feature:<name>` or `/features action:disable feature:<name>` to toggle features, "
                                     "and `/log` to configure logging.")
                    .add_field("Captcha",    flag(gs.feat_captcha),    true)
                    .add_field("Chat",       flag(gs.feat_chat),       true)
                    .add_field("GitHub",     flag(gs.feat_github),     true)
                    .add_field("Moderation", flag(gs.feat_moderation), true)
                    .add_field("Phone",      flag(gs.feat_phone),      true)
                    .add_field("Automod",    flag(gs.feat_automod),    true)
                    .add_field("\u200b", "\u200b", true)
                    .add_field(" Logging ", "", false)
                    .add_field("Modlogs",   log_chan(gs.modlog_channel),   true)
                    .add_field("Chatlogs",  log_chan(gs.chatlog_channel),  true)
                    .add_field("Otherlogs", log_chan(gs.otherlog_channel), true)
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));

                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            // 2. Enable / Disable Action Validation
            if (action != "enable" && action != "disable") {
                event.reply("Invalid action **" + action + "**. Use `enable` or `disable`.");
                return;
            }

            if (feature.empty()) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title("Missing Feature Argument")
                    .set_description("Please specify a feature to " + action + ".\n"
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

            bool recognized = false;
            for (const auto& v : valid_features) {
                if (v == feature) { recognized = true; break; }
            }

            if (!recognized) {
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
            init_guild(event.command.guild_id, db);

            bool enabling = (action == "enable");
            bool current_state = get_feature(event.command.guild_id, feature, db);

            if (enabling == current_state) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title(enabling ? "Already Enabled" : "Already Disabled")
                    .set_description("The **" + feature + "** feature is already " +
                                     (enabling ? "enabled" : "disabled") + " for this server.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            set_feature(event.command.guild_id, feature, enabling, db);

            auto delete_callback = [event, feature, enabling](const dpp::confirmation_callback_t& cb) {
                if (cb.is_error()) {
                    double retry_after = static_cast<double>(cb.http_info.ratelimit_retry_after);
                    if (retry_after <= 0.0) retry_after = 20.0;

                    event.owner->start_timer([event](dpp::timer th) {
                        event.owner->stop_timer(th);
                        event.owner->guild_bulk_command_delete(event.command.guild_id);
                    }, static_cast<uint64_t>(std::ceil(retry_after)));
                }

                dpp::embed embed = dpp::embed()
                    .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                    .set_title(std::string("Feature ") + (enabling ? "Enabled" : "Disabled"))
                    .set_description("The **" + feature + "** feature has been " +
                                     (enabling ? "enabled" : "disabled") + " and guild commands updated.")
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
