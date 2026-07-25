#pragma once
#include "../../handler.hpp"
#include "integrations/database.hpp"
#include <dpp/dpp.h>
#include <ctime>
#include <string>

extern SQLite::Database& get_db();

inline Command create_serverinfo_command() {
    return Command{
        .name = "serverinfo",
        .description = "Display information about the current server",
        .parameters = {},
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "chat", get_db())) {
                event.reply(dpp::message("❌ The **chat** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::guild* g = dpp::find_guild(event.command.guild_id);

            if (!g) {
                event.reply("Could not retrieve information for this server.");
                return;
            }

            std::string icon_url = g->get_icon_url();
            std::string owner_mention = "<@" + std::to_string(g->owner_id) + ">";

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title(g->name)
                .add_field("Server ID", std::to_string(g->id), true)
                .add_field("Owner", owner_mention, true)
                .add_field("Members", std::to_string(g->member_count), true)
                .add_field("Roles", std::to_string(g->roles.size()), true)
                .add_field("Channels", std::to_string(g->channels.size()), true)
                .add_field("Verification Level", std::to_string(static_cast<int>(g->verification_level)), true)
                .set_footer(
                    dpp::embed_footer()
                        .set_text("Wenlock Server Info")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            if (!icon_url.empty()) {
                embed.set_thumbnail(icon_url);
            }

            event.reply(dpp::message(event.command.channel_id, embed));
        }
    };
}
