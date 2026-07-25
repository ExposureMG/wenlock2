#pragma once
#include "handler.hpp"
#include <algorithm>
#include <cctype>
#include <dpp/dpp.h>

inline Command create_help_command() {
    return Command{
        .name = "help",
        .description = "Display help and command information for Wenlock",
        .parameters = {
            {"category", {dpp::co_string, "Category: all, modlogs, serverlogs, otherlogs, moderation, captcha, chat, automod, scraper", false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            std::string cat;
            try {
                cat = std::get<std::string>(event.get_parameter("category"));
                for (auto& c : cat) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            if (cat.empty() || cat == "all") {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::sti_blue)
                    .set_title("📖 Wenlock Help")
                    .set_description("Use `/help category:<name>` for specific details on a feature or log category.")
                    .add_field("🛡️ Moderation", "`/ban`, `/kick`, `/mute`, `/warn`, `/case`, `/role`", false)
                    .add_field("🔒 Captcha", "`/verify` - CAPTCHA verification for users", false)
                    .add_field("💬 Chat", "`/status`, `/serverinfo`, `/userinfo`, `/av`", false)
                    .add_field("📱 Scraper / Phone", "`/search <query> [scraper]` - Search GSMArena & PhoneDB", false)
                    .add_field("⚙️ Setup", "`/setup sub:<setting> status:<enabled|disabled>`", false)
                    .add_field("📜 Categories", "`modlogs`, `serverlogs`, `otherlogs`, `moderation`, `captcha`, `chat`, `automod`, `scraper`", false)
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Bot")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.reply(dpp::message(event.command.channel_id, embed));
                return;
            }

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock Category Help")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            if (cat == "modlogs") {
                embed.set_title("📖 Help: Modlogs")
                     .set_description("Modlogs records moderation actions (bans, kicks, warnings, timeouts).\n\n"
                                      "**Setup:** `/setup sub:modlogs status:enabled [channel]`");
            } else if (cat == "serverlogs" || cat == "chatlogs") {
                embed.set_title("📖 Help: Serverlogs / Chatlogs")
                     .set_description("Serverlogs tracks message edits, message deletions, and chat events.\n\n"
                                      "**Setup:** `/setup sub:serverlogs status:enabled [channel]`");
            } else if (cat == "otherlogs") {
                embed.set_title("📖 Help: Otherlogs")
                     .set_description("Otherlogs records server settings updates, channel creation/deletion, and role updates.\n\n"
                                      "**Setup:** `/setup sub:otherlogs status:enabled [channel]`");
            } else if (cat == "moderation") {
                embed.set_title("📖 Help: Moderation")
                     .set_description("Moderation tools for managing members.\n\n"
                                      "**Commands:** `/ban`, `/kick`, `/mute`, `/warn`, `/case`, `/role`\n"
                                      "**Setup:** `/setup sub:moderation status:enabled`");
            } else if (cat == "captcha") {
                embed.set_title("📖 Help: Captcha")
                     .set_description("Restricts server entry until users complete CAPTCHA verification.\n\n"
                                      "**Commands:** `/verify`\n"
                                      "**Setup:** `/setup sub:captcha status:enabled channel:<chan> role:<role>`");
            } else if (cat == "chat") {
                embed.set_title("📖 Help: Chat")
                     .set_description("Utility commands for server info and user avatars.\n\n"
                                      "**Commands:** `/status`, `/serverinfo`, `/userinfo`, `/av`\n"
                                      "**Setup:** `/setup sub:chat status:enabled`");
            } else if (cat == "automod") {
                embed.set_title("📖 Help: Automod")
                     .set_description("Automatically removes messages containing prohibited words and logs warnings.\n\n"
                                      "**Setup:** `/setup sub:automod status:enabled`");
            } else if (cat == "scraper" || cat == "phone") {
                embed.set_title("📖 Help: Scraper / Phone")
                     .set_description("Search mobile phone specs from GSMArena and PhoneDB.\n\n"
                                      "**Commands:** `/search <query> [scraper]`\n"
                                      "**Setup:** `/setup sub:scraper status:enabled`");
            } else {
                embed.set_title("Unknown Category: " + cat)
                     .set_description("Valid categories: `all`, `modlogs`, `serverlogs`, `otherlogs`, `moderation`, `captcha`, `chat`, `automod`, `scraper`");
            }

            event.reply(dpp::message(event.command.channel_id, embed));
        }
    };
}
