#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"

extern Database& get_db();

inline Command create_role_command() {
    return Command{
        .name = "role",
        .description = "Toggle a role for a user",
        .parameters = {
            {"user",   {dpp::co_user,   "The member to modify",           true}},
            {"role",   {dpp::co_role,   "The role to toggle",             true}},
            {"action", {dpp::co_string, "\"add\", \"remove\", or toggle if empty", false}}
        },
        .default_permissions = dpp::p_manage_roles,
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "moderation", get_db())) {
                event.reply(dpp::message("❌ The **moderation** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            auto perms = event.command.get_resolved_permission(event.command.usr.id);
            if (!perms.can(dpp::p_manage_roles) && !perms.can(dpp::p_administrator)) {
                event.reply(dpp::message("❌ You need **Manage Roles** permission to use `/role`.").set_flags(dpp::m_ephemeral));
                return;
            }

            dpp::snowflake target_id = std::get<dpp::snowflake>(event.get_parameter("user"));
            dpp::snowflake role_id   = std::get<dpp::snowflake>(event.get_parameter("role"));

            std::string action_str;
            try {
                action_str = std::get<std::string>(event.get_parameter("action"));
                for (auto& c : action_str) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } catch (...) {}

            event.thinking();

            event.owner->guild_get_member(event.command.guild_id, target_id, [event, target_id, role_id, action_str](const dpp::confirmation_callback_t& cb) {
                std::string display_name = std::to_string(target_id);
                std::string avatar_url;
                bool has_role = false;

                if (!cb.is_error()) {
                    const auto& m = std::get<dpp::guild_member>(cb.value);
                    display_name = m.get_nickname().empty() ? m.get_user()->format_username() : m.get_nickname();
                    avatar_url   = m.get_user()->get_avatar_url();

                    for (const auto& r : m.get_roles()) {
                        if (r == role_id) {
                            has_role = true;
                            break;
                        }
                    }
                }

                bool do_add = false;
                if (action_str == "add") {
                    do_add = true;
                } else if (action_str == "remove") {
                    do_add = false;
                } else {
                    do_add = !has_role;
                }

                auto finish = [event, target_id, display_name, avatar_url, role_id, do_add](const dpp::confirmation_callback_t& role_cb) {
                    if (role_cb.is_error()) {
                        std::string verb = do_add ? "add" : "remove";
                        dpp::embed embed = dpp::embed()
                            .set_color(dpp::colors::red)
                            .set_title("Role " + std::string(do_add ? "Add" : "Remove") + " Failed")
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

                    int64_t case_id = add_mod_case(event.command.guild_id, "role", target_id, event.command.usr.id,
                                                   (do_add ? "Role added: " : "Role removed: ") + role_id.str(), "", get_db());

                    std::string past_tense = do_add ? "added to" : "removed from";
                    dpp::embed embed = dpp::embed()
                        .set_color(dpp::colors::sti_blue)
                        .set_title("Role " + std::string(do_add ? "Added" : "Removed") + (case_id > 0 ? (" (Case #" + std::to_string(case_id) + ")") : ""))
                        .set_description("Role <@&" + role_id.str() + "> has been " + past_tense +
                                         " **" + display_name + "**.")
                        .set_footer(
                            dpp::embed_footer()
                            .set_text("Case #" + std::to_string(case_id) + " • Wenlock Moderation")
                            .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                        )
                        .set_timestamp(time(0));

                    if (!avatar_url.empty()) {
                        embed.set_thumbnail(avatar_url);
                    }

                    event.edit_original_response(dpp::message(event.command.channel_id, embed));
                };

                if (do_add) {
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
