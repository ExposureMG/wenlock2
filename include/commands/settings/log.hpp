#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"
#include <algorithm>
#include <cctype>

extern Database& get_db();

inline Command create_log_command() {
    return Command{
        .name = "log",
        .description = "Configure logging channels for this server",
        .parameters = {
            {"flag",    {dpp::co_string,  "Log category: modlogs, chatlogs, otherlogs", true}},
            {"action",  {dpp::co_string,  "\"enable\" or \"disable\"",                  false}},
            {"channel", {dpp::co_channel, "Target channel for logs",                    false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            std::string flag_name;
            try {
                flag_name = std::get<std::string>(event.get_parameter("flag"));
            } catch (...) {
                event.reply("Please specify a log **flag** (category).");
                return;
            }

            for (auto& c : flag_name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            if (flag_name != "modlogs" && flag_name != "chatlogs" && flag_name != "otherlogs" &&
                flag_name != "modlog"  && flag_name != "chatlog"  && flag_name != "otherlog") {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Unknown Log Category")
                    .set_description("**" + flag_name + "** is not a valid log category.\n"
                                     "Valid flags: `modlogs`, `chatlogs`, `otherlogs`")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.reply(dpp::message(event.command.channel_id, embed));
                return;
            }

            std::string action;
            try {
                action = std::get<std::string>(event.get_parameter("action"));
                for (auto& c : action) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            dpp::snowflake target_channel = 0;
            try {
                target_channel = std::get<dpp::snowflake>(event.get_parameter("channel"));
            } catch (...) {}

            if (action == "disable") {
                target_channel = 0;
            } else if (action == "enable" && target_channel == 0) {
                target_channel = event.command.channel_id;
            } else if (action.empty() && target_channel == 0) {
                target_channel = event.command.channel_id;
            }

            event.thinking();

            auto& db = get_db();
            init_guild(event.command.guild_id, db);

            set_log_channel(event.command.guild_id, flag_name, target_channel, db);

            auto settings = get_guild_settings(event.command.guild_id, db);

            auto format_chan = [](dpp::snowflake cid) -> std::string {
                return cid != 0 ? ":green_circle: <#" + cid.str() + ">" : ":red_circle: Disabled";
            };

            bool enabling = (target_channel != 0);

            dpp::embed embed = dpp::embed()
                .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                .set_title(std::string("Log Channel ") + (enabling ? "Updated" : "Disabled"))
                .set_description("**" + flag_name + "** logging has been " +
                                 (enabling ? "set to <#" + target_channel.str() + ">." : "disabled."))
                .add_field("Modlogs",   format_chan(settings ? settings->modlog_channel   : dpp::snowflake(0)), true)
                .add_field("Chatlogs",  format_chan(settings ? settings->chatlog_channel  : dpp::snowflake(0)), true)
                .add_field("Otherlogs", format_chan(settings ? settings->otherlog_channel : dpp::snowflake(0)), true)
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
