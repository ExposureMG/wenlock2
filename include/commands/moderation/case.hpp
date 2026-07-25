#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern Database& get_db();

inline Command create_case_command() {
    return Command{
        .name = "case",
        .description = "List or delete moderation cases for a user",
        .parameters = {
            {"action", {dpp::co_string,  "\"list\" or \"delete\"",              true}},
            {"user",   {dpp::co_user,    "User to look up (defaults to you)",   false}},
            {"id",     {dpp::co_integer, "Case ID (required when deleting)",    false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            //  Action 
            std::string action;
            try {
                action = std::get<std::string>(event.get_parameter("action"));
            } catch (...) {
                event.reply("Please specify an action: `list` or `delete`.");
                return;
            }
            for (auto& c : action) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            if (action != "list" && action != "delete") {
                event.reply("Invalid action **" + action + "**. Use `list` or `delete`.");
                return;
            }

            //  Target user (resolved — no async HTTP needed) 
            // If no user arg was supplied, default to the invoking member.
            dpp::snowflake target_id;
            std::string    display_name;
            std::string    avatar_url;

            bool user_provided = false;
            try {
                target_id    = std::get<dpp::snowflake>(event.get_parameter("user"));
                user_provided = true;
            } catch (...) {
                // Default to self
                target_id = event.command.usr.id;
            }

            if (user_provided) {
                // Pull display name + avatar from the resolved set (already in the payload)
                auto member_it = event.command.resolved.members.find(target_id);
                auto user_it   = event.command.resolved.users.find(target_id);

                if (member_it != event.command.resolved.members.end() &&
                    !member_it->second.get_nickname().empty()) {
                    display_name = member_it->second.get_nickname();
                } else if (user_it != event.command.resolved.users.end()) {
                    display_name = user_it->second.format_username();
                } else {
                    display_name = std::to_string(target_id);
                }

                if (user_it != event.command.resolved.users.end()) {
                    avatar_url = user_it->second.get_avatar_url();
                }
            } else {
                // Self — member and user objects are always present on the event
                display_name = event.command.member.get_nickname().empty()
                    ? event.command.usr.format_username()
                    : event.command.member.get_nickname();
                avatar_url = event.command.usr.get_avatar_url();
            }

            //  Case ID (only needed for delete) 
            int64_t case_id = 0;
            if (action == "delete") {
                try {
                    case_id = std::get<int64_t>(event.get_parameter("id"));
                } catch (...) {
                    event.reply("Please provide a case **id** when using `/case delete`.");
                    return;
                }
            }

            event.thinking();

            auto& db = get_db();

            //  LIST 
            if (action == "list") {
                auto cases = get_guild_mod_cases(event.command.guild_id, db, target_id);

                if (cases.empty()) {
                    dpp::embed embed = dpp::embed()
                        .set_color(dpp::colors::sti_blue)
                        .set_title("Cases for " + display_name)
                        .set_description("No moderation cases found.")
                        .set_footer(
                            dpp::embed_footer()
                            .set_text("Wenlock Moderation")
                            .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                        )
                        .set_timestamp(time(0));
                    if (!avatar_url.empty()) embed.set_thumbnail(avatar_url);
                    event.edit_original_response(dpp::message(event.command.channel_id, embed));
                    return;
                }

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::sti_blue)
                    .set_title("Cases for " + display_name)
                    .set_description("Found **" + std::to_string(cases.size()) + "** case(s).")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Moderation")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));

                if (!avatar_url.empty()) embed.set_thumbnail(avatar_url);

                // Discord embeds cap at 25 fields; show the 25 most recent cases
                size_t limit = std::min(cases.size(), size_t(25));
                for (size_t i = 0; i < limit; ++i) {
                    const auto& mc = cases[i];
                    std::string field_value =
                        "**Action:** " + mc.action + "\n"
                        "**Mod:** <@" + std::to_string(mc.mod_id) + ">\n"
                        "**Reason:** " + mc.reason +
                        (mc.extra.empty() ? "" : "\n**Details:** " + mc.extra) + "\n"
                        "*" + mc.created_at + "*";
                    embed.add_field("Case #" + std::to_string(mc.case_id), field_value, false);
                }

                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            //  DELETE 
            bool removed = delete_mod_case(event.command.guild_id, case_id, db);

            if (!removed) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Case Not Found")
                    .set_description("No case with ID **#" + std::to_string(case_id) +
                                     "** exists in this server.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Moderation")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            dpp::snowflake log_channel = get_log_channel(event.command.guild_id, "modlogs", db);
            if (log_channel != 0) {
                dpp::embed log_embed = dpp::embed()
                    .set_color(dpp::colors::orange)
                    .set_title("Moderation Case Deleted")
                    .set_description("Case **#" + std::to_string(case_id) + "** was deleted by <@" + event.command.usr.id.str() + ">.")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock Modlogs")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.owner->message_create(dpp::message(log_channel, log_embed));
            }

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::green)
                .set_title("Case Deleted")
                .set_description("Case **#" + std::to_string(case_id) + "** has been deleted.")
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock Moderation")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            event.edit_original_response(dpp::message(event.command.channel_id, embed));
        }
    };
}
