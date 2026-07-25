#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern SQLite::Database& get_db();

inline Command create_role_command() {
    return Command{
        .name = "role",
        .description = "Add or remove a role from a member",
        .parameters = {
            {"user",   {dpp::co_user,   "The member to modify",           true}},
            {"role",   {dpp::co_role,   "The role to add or remove",      true}},
            {"action", {dpp::co_string, "\"add\" or \"remove\"",          true}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = std::get<dpp::snowflake>(event.get_parameter("user"));
            dpp::snowflake role_id   = std::get<dpp::snowflake>(event.get_parameter("role"));

            std::string action;
            try {
                action = std::get<std::string>(event.get_parameter("action"));
            } catch (...) {
                event.reply("Please specify an action: `add` or `remove`.");
                return;
            }

            // Normalise to lowercase
            for (auto& c : action) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            if (action != "add" && action != "remove") {
                event.reply("Invalid action **" + action + "**. Use `add` or `remove`.");
                return;
            }

            event.thinking();

            event.owner->user_get(target_id, [event, target_id, role_id, action](const dpp::confirmation_callback_t& cb) {
                std::string display_name = std::to_string(target_id);
                std::string avatar_url;

                if (!cb.is_error()) {
                    const auto& u = std::get<dpp::user_identified>(cb.value);
                    display_name = u.format_username();
                    avatar_url   = u.get_avatar_url();
                }

                auto finish = [event, display_name, avatar_url, role_id, action](const dpp::confirmation_callback_t& role_cb) {
                    if (role_cb.is_error()) {
                        std::string verb = (action == "add") ? "add" : "remove";
                        dpp::embed embed = dpp::embed()
                            .set_color(dpp::colors::red)
                            .set_title("Role " + std::string(action == "add" ? "Add" : "Remove") + " Failed")
                            .set_description("Could not " + verb + " role <@&" + role_id.str() +
                                             "> for **" + display_name + "**.\n> " + role_cb.get_error().message)
                            .set_footer(
                                dpp::embed_footer()
                                .set_text("Wenlock Moderation")
                                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                            )
                            .set_timestamp(time(0));
                        event.edit_original_response(dpp::message(event.command.channel_id, embed));
                        return;
                    }

                    std::string past_tense = (action == "add") ? "added to" : "removed from";
                    dpp::embed embed = dpp::embed()
                        .set_color(dpp::colors::sti_blue)
                        .set_title("Role " + std::string(action == "add" ? "Added" : "Removed"))
                        .set_description("Role <@&" + role_id.str() + "> has been " + past_tense +
                                         " **" + display_name + "**.")
                        .set_footer(
                            dpp::embed_footer()
                            .set_text("Wenlock Moderation")
                            .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                        )
                        .set_timestamp(time(0));

                    if (!avatar_url.empty()) {
                        embed.set_thumbnail(avatar_url);
                    }

                    event.edit_original_response(dpp::message(event.command.channel_id, embed));
                };

                if (action == "add") {
                    event.owner->guild_member_add_role(
                        event.command.guild_id, target_id, role_id, finish
                    );
                } else {
                    event.owner->guild_member_delete_role(
                        event.command.guild_id, target_id, role_id, finish
                    );
                }
            });
        }
    };
}
