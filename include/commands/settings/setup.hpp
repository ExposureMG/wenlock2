#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <dpp/dpp.h>
#include <mutex>

extern Database& get_db();

inline Command create_setup_command(Database& db, std::mutex& db_mutex) {
    return Command{
        .name = "setup",
        .description = "Configure server features, logging channels, and captcha",
        .parameters = {
            {"sub",     {dpp::co_string,  "Setting: modlogs, serverlogs, otherlogs, moderation, captcha, chat, automod, scraper, welcomer", false}},
            {"status",  {dpp::co_string,  "\"enabled\" or \"disabled\"", false}},
            {"channel", {dpp::co_channel, "Target channel for logging, captcha, or welcomer", false}},
            {"role",    {dpp::co_role,    "Role for captcha verification", false}}
        },
        .default_permissions = dpp::p_manage_guild,
        .handler = [&db, &db_mutex](const dpp::slashcommand_t& event) {
            // Admin / Manage Guild check
            if (!event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_administrator) &&
                !event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_manage_guild)) {
                event.reply(dpp::message("❌ You need **Administrator** or **Manage Server** permission to use `/setup`.").set_flags(dpp::m_ephemeral));
                return;
            }

            std::string sub, status;
            try {
                sub = std::get<std::string>(event.get_parameter("sub"));
                for (auto& c : sub) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            try {
                status = std::get<std::string>(event.get_parameter("status"));
                for (auto& c : status) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            dpp::snowflake channel_id = 0;
            try {
                channel_id = std::get<dpp::snowflake>(event.get_parameter("channel"));
            } catch (...) {}

            dpp::snowflake role_id = 0;
            try {
                role_id = std::get<dpp::snowflake>(event.get_parameter("role"));
            } catch (...) {}

            // Handle case where user passed status as sub or vice versa
            if (sub == "enabled" || sub == "disabled" || sub == "enable" || sub == "disable") {
                std::swap(sub, status);
            }

            // 1. If sub is empty, show current server setup overview
            if (sub.empty()) {
                event.thinking();
                std::lock_guard<std::mutex> lock(db_mutex);
                init_guild(event.command.guild_id, db);
                auto settings = get_guild_settings(event.command.guild_id, db);
                if (!settings.has_value()) {
                    event.edit_original_response(dpp::message("Could not load server settings."));
                    return;
                }
                const auto& gs = settings.value();

                auto flag = [](bool enabled) -> std::string {
                    return enabled ? ":green_circle: Enabled" : ":red_circle: Disabled";
                };
                auto chan = [](dpp::snowflake cid) -> std::string {
                    return cid != 0 ? ":green_circle: <#" + cid.str() + ">" : ":red_circle: Disabled";
                };

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::sti_blue)
                    .set_title("⚙️ Server Setup Overview")
                    .set_description("Use `/setup sub:<setting> status:<enabled|disabled> [channel] [role]` to configure options.")
                    .add_field("Moderation", flag(gs.feat_moderation), true)
                    .add_field("Captcha",    flag(gs.feat_captcha),    true)
                    .add_field("Chat",       flag(gs.feat_chat),       true)
                    .add_field("Automod",    flag(gs.feat_automod),    true)
                    .add_field("Scraper",    flag(gs.feat_phone),      true)
                    .add_field("GitHub",     flag(gs.feat_github),     true)
                    .add_field("\u200b", "\u200b", true)
                    .add_field(" Logging Channels ", "", false)
                    .add_field("Modlogs",    chan(gs.modlog_channel),   true)
                    .add_field("Serverlogs", chan(gs.chatlog_channel),  true)
                    .add_field("Otherlogs",  chan(gs.otherlog_channel), true)
                    .add_field("Welcomer",   chan(gs.welcome_channel),  true)
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Setup")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));

                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            // Normalise status
            bool enabling = (status == "enabled" || status == "enable" || status == "on" || status == "true");
            bool disabling = (status == "disabled" || status == "disable" || status == "off" || status == "false");

            if (!enabling && !disabling) {
                if (channel_id != 0) {
                    enabling = true;
                } else {
                    event.reply("Please specify status: `enabled` or `disabled`.");
                    return;
                }
            }

            event.thinking();
            std::lock_guard<std::mutex> lock(db_mutex);
            init_guild(event.command.guild_id, db);

            // Log channels: modlogs, serverlogs (chatlogs), otherlogs
            if (sub == "modlogs" || sub == "modlog") {
                dpp::snowflake target = 0;
                if (enabling) target = (channel_id != 0 ? channel_id : event.command.channel_id);
                set_log_channel(event.command.guild_id, "modlogs", target, db);

                dpp::embed embed = dpp::embed()
                    .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                    .set_title("Modlogs Configuration")
                    .set_description(enabling ? ("✅ Modlogs set to <#" + target.str() + ">.") : "❌ Modlogs disabled.")
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(embed));
                return;

            } else if (sub == "serverlogs" || sub == "serverlog" || sub == "chatlogs" || sub == "chatlog") {
                dpp::snowflake target = 0;
                if (enabling) target = (channel_id != 0 ? channel_id : event.command.channel_id);
                set_log_channel(event.command.guild_id, "chatlogs", target, db);

                dpp::embed embed = dpp::embed()
                    .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                    .set_title("Serverlogs Configuration")
                    .set_description(enabling ? ("✅ Serverlogs set to <#" + target.str() + ">.") : "❌ Serverlogs disabled.")
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(embed));
                return;

            } else if (sub == "otherlogs" || sub == "otherlog") {
                dpp::snowflake target = 0;
                if (enabling) target = (channel_id != 0 ? channel_id : event.command.channel_id);
                set_log_channel(event.command.guild_id, "otherlogs", target, db);

                dpp::embed embed = dpp::embed()
                    .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                    .set_title("Otherlogs Configuration")
                    .set_description(enabling ? ("✅ Otherlogs set to <#" + target.str() + ">.") : "❌ Otherlogs disabled.")
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(embed));
                return;

            } else if (sub == "welcomer" || sub == "welcome") {
                dpp::snowflake target = 0;
                if (enabling) target = (channel_id != 0 ? channel_id : event.command.channel_id);
                set_welcome_channel(event.command.guild_id, target, db);

                dpp::embed embed = dpp::embed()
                    .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                    .set_title("Welcomer Configuration")
                    .set_description(enabling ? ("✅ Welcomer channel set to <#" + target.str() + ">.") : "❌ Welcomer disabled.")
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(embed));
                return;

            } else if (sub == "captcha") {
                set_feature(event.command.guild_id, "captcha", enabling, db);

                if (enabling && channel_id != 0 && role_id != 0) {
                    // Send verification message with Verify button to specified channel
                    dpp::embed verify_embed = dpp::embed()
                        .set_color(dpp::colors::sti_blue)
                        .set_title("🔒 Server Verification")
                        .set_description("Welcome! To access the server, click the **Verify** button below to complete your CAPTCHA verification.")
                        .set_footer(
                            dpp::embed_footer()
                            .set_text("Wenlock Verification System")
                            .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                        )
                        .set_timestamp(time(0));

                    dpp::message msg(channel_id, verify_embed);
                    msg.add_component(
                        dpp::component().add_component(
                            dpp::component()
                                .set_label("Verify")
                                .set_type(dpp::cot_button)
                                .set_style(dpp::cos_success)
                                .set_id("start_verify_button")
                        )
                    );

                    event.owner->message_create(msg, [event, channel_id, role_id, &db](const dpp::confirmation_callback_t& confirmation) {
                        if (confirmation.is_error()) {
                            event.edit_original_response(dpp::message("⚠️ Captcha enabled, but failed to post verify embed. Check permissions."));
                            return;
                        }
                        dpp::message created_msg = std::get<dpp::message>(confirmation.value);
                        set_captcha_config(event.command.guild_id, channel_id, role_id, created_msg.id, db);

                        dpp::embed res = dpp::embed()
                            .set_color(dpp::colors::green)
                            .set_title("Captcha Setup Complete")
                            .set_description("✅ Captcha enabled!\n• Channel: <#" + channel_id.str() + ">\n• Role: <@&" + role_id.str() + ">")
                            .set_timestamp(time(0));
                        event.edit_original_response(dpp::message(res));
                    });
                    return;
                } else {
                    dpp::embed res = dpp::embed()
                        .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                        .set_title("Captcha Configuration")
                        .set_description(enabling
                            ? "✅ Captcha feature enabled. Provide `channel:` and `role:` to post the verification embed."
                            : "❌ Captcha feature disabled.")
                        .set_timestamp(time(0));
                    event.edit_original_response(dpp::message(res));
                    return;
                }

            } else if (sub == "moderation" || sub == "chat" || sub == "automod" || sub == "scraper" || sub == "phone" || sub == "github") {
                std::string feat_key = (sub == "scraper") ? "phone" : sub;
                set_feature(event.command.guild_id, feat_key, enabling, db);

                if (feat_key == "moderation") {
                    if (enabling) enable_mod_cases(event.command.guild_id, db);
                }

                dpp::embed embed = dpp::embed()
                    .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                    .set_title("Feature Configuration")
                    .set_description("The **" + sub + "** feature has been " + (enabling ? "enabled" : "disabled") + ".")
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(embed));

                // Bulk command delete to force command refresh for guild if feature changed
                event.owner->guild_bulk_command_delete(event.command.guild_id);
                return;
            } else {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Unknown Setting")
                    .set_description("Unknown setting: **" + sub + "**.\n"
                                     "Valid sub-settings:\n"
                                     "• `modlogs`, `serverlogs`, `otherlogs` (logging)\n"
                                     "• `moderation`, `captcha`, `chat`, `automod`, `scraper`, `welcomer` (features)")
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(embed));
                return;
            }
        }
    };
}
