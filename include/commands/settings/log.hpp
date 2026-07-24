#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern SQLite::Database& get_db();

inline Command create_log_command() {
    return Command{
        .name = "log",
        .description = "Enable or disable a logging category for this server",
        .parameters = {
            {"flag",   {dpp::co_string, "Log category: modlogs, chatlogs, otherlogs", true}},
            {"action", {dpp::co_string, "\"enable\" or \"disable\"",                  true}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            std::string flag_name, action;
            try {
                flag_name = std::get<std::string>(event.get_parameter("flag"));
                action    = std::get<std::string>(event.get_parameter("action"));
            } catch (...) {
                event.reply("Please specify both a log **flag** and an **action**.");
                return;
            }

            // Normalise to lowercase
            for (auto& c : flag_name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (auto& c : action)    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            // Resolve flag name → bit constant
            int flag_bit = 0;
            if      (flag_name == "modlogs")   flag_bit = LOG_FLAG_MODLOGS;
            else if (flag_name == "chatlogs")  flag_bit = LOG_FLAG_CHATLOGS;
            else if (flag_name == "otherlogs") flag_bit = LOG_FLAG_OTHERLOGS;
            else {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Unknown Log Flag")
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

            if (action != "enable" && action != "disable") {
                event.reply("Invalid action **" + action + "**. Use `enable` or `disable`.");
                return;
            }

            event.thinking();

            bool enabling = (action == "enable");
            auto& db = get_db();

            // Ensure the guild row exists
            init_guild(event.command.guild_id, db);

            int current = get_log_flags(event.command.guild_id, db);
            bool already = has_log_flag(current, flag_bit);

            if (enabling && already) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title("Already Enabled")
                    .set_description("The **" + flag_name + "** log is already enabled.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            if (!enabling && !already) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::yellow)
                    .set_title("Already Disabled")
                    .set_description("The **" + flag_name + "** log is already disabled.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Settings")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            set_log_flag(event.command.guild_id, flag_bit, enabling, db);

            // Build updated state for the confirmation embed
            int updated = enabling ? (current | flag_bit) : (current & ~flag_bit);

            dpp::embed embed = dpp::embed()
                .set_color(enabling ? dpp::colors::green : dpp::colors::red)
                .set_title(std::string("Log ") + (enabling ? "Enabled" : "Disabled"))
                .set_description("**" + flag_name + "** logging has been " +
                                 (enabling ? "enabled" : "disabled") + ".")
                .add_field("Modlogs",   has_log_flag(updated, LOG_FLAG_MODLOGS)   ? ":green_circle: On" : ":red_circle: Off", true)
                .add_field("Chatlogs",  has_log_flag(updated, LOG_FLAG_CHATLOGS)  ? ":green_circle: On" : ":red_circle: Off", true)
                .add_field("Otherlogs", has_log_flag(updated, LOG_FLAG_OTHERLOGS) ? ":green_circle: On" : ":red_circle: Off", true)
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
