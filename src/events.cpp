#include "events.hpp"
#include "integrations/database.hpp"
#include "integrations/filter.hpp"
#include "integrations/gsmarena.hpp"
#include "integrations/phonedb.hpp"
#include "log.hpp"
#include <dpp/dpp.h>
#include <dpp/json.h>
#include <mutex>

// Shared database accessor defined in main.cpp
extern Database& get_db();

void register_events(dpp::cluster& bot, CommandManager& cmd_manager,
                     std::mutex& db_mutex) {

    //  Ready 
    bot.on_ready([&bot](const dpp::ready_t&) {
        bot.set_presence(dpp::presence(dpp::ps_online, dpp::at_game, "with his dih"));
        Log::Info("Bot is online. Commands are NOT being registered (use --register).");
    });

    //  Slash commands 
    bot.on_slashcommand([&cmd_manager](const dpp::slashcommand_t& event) {
        cmd_manager.handle_command(event);
    });

    //  Message create: captcha channel auto-delete & automod chat filter 
    bot.on_message_create([&bot, &db_mutex](const dpp::message_create_t& event) {
        if (event.msg.author.is_bot()) return;

        // 1. Automod chat filter check
        bool automod_enabled = false;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            automod_enabled = get_feature(event.msg.guild_id, "automod", get_db());
        }

        if (automod_enabled && contains_filtered_words(event.msg.content)) {
            // Delete violating message
            bot.message_delete(event.msg.id, event.msg.channel_id);

            // Record warning case in database
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                add_mod_case(
                    event.msg.guild_id,
                    "warn",
                    event.msg.author.id,
                    bot.me.id,
                    "Automod: Triggered chat filter",
                    "",
                    get_db()
                );
            }

            // Send warning embed to channel
            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::red)
                .set_title("Automod Warning")
                .set_description("<@" + std::to_string(event.msg.author.id) + ">, your message was removed for containing prohibited language.")
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock Automod")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            bot.message_create(dpp::message(event.msg.channel_id, embed));
            return;
        }

        // 2. Captcha channel auto-delete check
        CaptchaConfig config;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            config = get_captcha_config(event.msg.guild_id, get_db());
        }

        if (config.channel_id != 0 && event.msg.channel_id == config.channel_id) {
            if (config.message_id == 0 || event.msg.id != config.message_id) {
                bot.message_delete(event.msg.id, event.msg.channel_id);
            }
        }
    });

    //  Message update (edit) log 
    bot.on_message_update([&bot, &db_mutex](const dpp::message_update_t& event) {
        if (event.msg.author.is_bot()) return;
        if (event.msg.guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(event.msg.guild_id, "modlogs", get_db());
        }
        if (log_channel == 0) return;

        std::string content = event.msg.content.empty() ? "*[No text content]*" : event.msg.content;
        std::string msg_link = "https://discord.com/channels/" +
                               std::to_string(event.msg.guild_id) + "/" +
                               std::to_string(event.msg.channel_id) + "/" +
                               std::to_string(event.msg.id);

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::yellow)
            .set_title("Message Edited")
            .set_description("A message by <@" + std::to_string(event.msg.author.id) +
                             "> was edited in <#" + std::to_string(event.msg.channel_id) + ">.")
            .add_field("Updated Content", content, false)
            .add_field("Jump to Message", "[Click here](" + msg_link + ")", false)
            .set_footer(
                dpp::embed_footer()
                .set_text("User ID: " + std::to_string(event.msg.author.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Message delete log 
    bot.on_message_delete([&bot, &db_mutex](const dpp::message_delete_t& event) {
        if (event.guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(event.guild_id, "modlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::red)
            .set_title("Message Deleted")
            .set_description("A message was deleted in <#" + std::to_string(event.channel_id) + ">.")
            .add_field("Message ID", std::to_string(event.id), true)
            .set_footer(
                dpp::embed_footer()
                .set_text("Wenlock Modlogs")
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Bulk message delete log 
    bot.on_message_delete_bulk([&bot, &db_mutex](const dpp::message_delete_bulk_t& event) {
        dpp::snowflake guild_id = event.deleting_guild.id;
        dpp::snowflake channel_id = event.deleting_channel.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "modlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::red)
            .set_title("Bulk Messages Deleted")
            .set_description("**" + std::to_string(event.deleted.size()) +
                             "** messages were deleted in <#" + std::to_string(channel_id) + ">.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Wenlock Modlogs")
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Button clicks 
    bot.on_button_click([&bot, &db_mutex](const dpp::button_click_t& event) {

        if (event.custom_id == "start_verify_button") {
            CaptchaConfig config;
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                config = get_captcha_config(event.command.guild_id, get_db());
            }

            if (config.channel_id == 0) {
                event.reply(dpp::message(
                    "❌ Captcha hasn't been configured yet."
                ).set_flags(dpp::m_ephemeral));
                return;
            }

            std::string user_id_str = std::to_string(event.command.usr.id);
            std::string captcha_url = "https://wenlock.zapto.org/verify/" + user_id_str;

            dpp::message msg;
            msg.set_content(
                "🔗 **CAPTCHA Verification**\n"
                "Complete your CAPTCHA using the link below, then click the **Check** button "
                "to unlock server access:\n" + captcha_url
            );
            msg.set_flags(dpp::m_ephemeral);

            dpp::component check_button;
            check_button.set_type(dpp::cot_button)
                        .set_label("Check")
                        .set_style(dpp::cos_success)
                        .set_id("verify_check_button");

            msg.add_component(
                dpp::component()
                    .set_type(dpp::cot_action_row)
                    .add_component(check_button)
            );

            event.reply(msg);

        } else if (event.custom_id == "verify_check_button") {
            CaptchaConfig config;
            {
                std::lock_guard<std::mutex> lock(db_mutex);
                config = get_captcha_config(event.command.guild_id, get_db());
            }

            if (config.channel_id == 0) {
                event.reply(dpp::message(
                    "❌ Captcha hasn't been configured yet."
                ).set_flags(dpp::m_ephemeral));
                return;
            }

            std::string user_id_str = std::to_string(event.command.usr.id);
            std::string url = "http://127.0.0.1:80/auth/check/" + user_id_str;

            bot.request(url, dpp::m_get,
                [event, role_id = config.role_id, &bot](const dpp::http_request_completion_t& res) {

                if (res.status == 200 && res.body == "verified") {
                    bot.guild_member_add_role(
                        event.command.guild_id,
                        event.command.usr.id,
                        role_id
                    );
                    event.reply(dpp::message(
                        "✅ Verification successful! Welcome to the server."
                    ).set_flags(dpp::m_ephemeral));
                } else {
                    event.reply(dpp::message(
                        "⚠️ You haven't completed the CAPTCHA yet. "
                        "Please finish it using the link provided."
                    ).set_flags(dpp::m_ephemeral));
                }
            });

        } else if (event.custom_id.rfind("appeal_accept_", 0) == 0 || event.custom_id.rfind("appeal_decline_", 0) == 0) {
            // Permission check: Admin / Manage Server / Ban Members only
            if (!event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_manage_guild) &&
                !event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_ban_members) &&
                !event.command.get_resolved_permission(event.command.usr.id).can(dpp::p_administrator)) {
                event.reply(dpp::message(
                    "❌ You need **Manage Server** or **Ban Members** permission to resolve ban appeals."
                ).set_flags(dpp::m_ephemeral));
                return;
            }

            bool is_accept = (event.custom_id.rfind("appeal_accept_", 0) == 0);
            std::string prefix = is_accept ? "appeal_accept_" : "appeal_decline_";
            std::string rest = event.custom_id.substr(prefix.length());

            size_t pos = rest.find('_');
            if (pos == std::string::npos) return;

            int64_t case_id = std::stoll(rest.substr(0, pos));
            dpp::snowflake target_id(rest.substr(pos + 1));

            std::string status_str = is_accept ? "accepted" : "declined";

            {
                std::lock_guard<std::mutex> lock(db_mutex);
                update_appeal_status(event.command.guild_id, case_id, status_str, get_db());
            }

            if (is_accept) {
                bot.guild_ban_delete(event.command.guild_id, target_id);
            }

            dpp::message msg = event.command.msg;
            if (!msg.embeds.empty()) {
                dpp::embed embed = msg.embeds[0];
                embed.set_color(is_accept ? dpp::colors::green : dpp::colors::red);
                embed.set_title(is_accept ? "✅ Ban Appeal Accepted" : "❌ Ban Appeal Declined");
                embed.add_field("Resolved By", "<@" + event.command.usr.id.str() + ">", false);
                msg.embeds[0] = embed;
                msg.components.clear();
                event.reply(dpp::ir_update_message, msg);
            } else {
                event.reply(dpp::message(
                    is_accept ? "✅ Appeal accepted and user unbanned." : "❌ Appeal declined."
                ).set_flags(dpp::m_ephemeral));
            }
        }
    });

    //  Select menus 
    bot.on_select_click([](const dpp::select_click_t& event) {

        if (event.custom_id == "test_dropdown") {
            std::string chosen = event.values.empty() ? "none" : event.values[0];
            event.reply(dpp::ir_update_message, "You selected option: " + chosen);

        } else if (event.custom_id == "phonesearch_result" || event.custom_id == "search_result") {
            if (event.values.empty()) {
                event.reply(dpp::ir_update_message, "No device selected.");
                return;
            }

            const std::string raw_val = event.values[0];

            if (raw_val.rfind("gsm:", 0) == 0) {
                std::string href = raw_val.substr(4);

                // Acknowledge immediately — spec fetch may take a moment
                event.reply(dpp::ir_deferred_update_message, "");

                GSMArenaDevice device = get_gsmarena_device(href);
                if (device.name.empty() && device.specs.empty()) {
                    dpp::embed err = dpp::embed()
                        .set_color(dpp::colors::red)
                        .set_description("Could not retrieve specifications for GSMArena device.");
                    event.edit_original_response(dpp::message(err));
                    return;
                }

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::sti_blue)
                    .set_url(device.url.empty() ? "https://www.gsmarena.com" : device.url)
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("GSMArena")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/"
                                  "gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));

                embed.set_title(device.name.empty() ? "Device Specifications" : device.name);
                if (!device.img.empty()) {
                    embed.set_thumbnail(device.img);
                }

                size_t limit = std::min(device.specs.size(), size_t(24));
                for (size_t i = 0; i < limit; ++i) {
                    std::string fname = device.specs[i].section.empty()
                        ? device.specs[i].field
                        : (device.specs[i].section + " - " + device.specs[i].field);
                    if (fname.length() > 256) fname = fname.substr(0, 253) + "...";

                    std::string val = device.specs[i].value;
                    if (val.length() > 1024) val = val.substr(0, 1021) + "...";
                    if (val.empty()) val = "N/A";

                    embed.add_field(fname, val, true);
                }

                event.edit_original_response(dpp::message(embed));
            } else {
                std::string device_id = raw_val;
                if (device_id.rfind("pdb:", 0) == 0) {
                    device_id = device_id.substr(4);
                }

                // Acknowledge immediately — spec fetch may take a moment
                event.reply(dpp::ir_deferred_update_message, "");

                auto specs = get_phonedb_specs(device_id);
                if (specs.empty()) {
                    dpp::embed err = dpp::embed()
                        .set_color(dpp::colors::red)
                        .set_description("Could not retrieve specifications for device ID `" +
                                         device_id + "`.");
                    event.edit_original_response(dpp::message(err));
                    return;
                }

                std::string brand, model;
                for (const auto& pair : specs) {
                    if (pair.first == "Brand") brand = pair.second;
                    if (pair.first == "Model") model = pair.second;
                }

                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::sti_blue)
                    .set_url("https://phonedb.net/index.php?m=device&id=" + device_id)
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("PhoneDB ID: " + device_id)
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/"
                                  "gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));

                embed.set_title((!brand.empty() || !model.empty())
                    ? brand + " " + model
                    : "Device Specifications");

                size_t limit = std::min(specs.size(), size_t(24));
                for (size_t i = 0; i < limit; ++i) {
                    std::string val = specs[i].second;
                    if (val.length() > 1024) val = val.substr(0, 1021) + "...";
                    embed.add_field(specs[i].first, val, true);
                }

                event.edit_original_response(dpp::message(embed));
            }
        }
    });

    //  Guild create (bot joins or guild becomes available) 
    bot.on_guild_create([&bot, &cmd_manager, &db_mutex](const dpp::guild_create_t& event) {
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            init_guild(event.created.id, get_db());
        }
        cmd_manager.register_commands(bot, event.created.id);
        Log::Info("Initialized database settings and registered commands for guild: {}", event.created.id);
    });

    //  Guild delete (bot leaves or guild deleted) 
    bot.on_guild_delete([&db_mutex](const dpp::guild_delete_t& event) {
        std::lock_guard<std::mutex> lock(db_mutex);
        delete_guild(event.deleted.id, get_db());
        Log::Info("Removed database settings and mod table for guild: {}", event.deleted.id);
    });

    //  Guild ban add log 
    bot.on_guild_ban_add([&bot, &db_mutex](const dpp::guild_ban_add_t& event) {
        dpp::snowflake guild_id = event.banning_guild.id;
        if (guild_id == 0) return;

        int64_t case_id = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            if (get_feature(guild_id, "moderation", get_db())) {
                case_id = add_mod_case(guild_id, "ban", event.banned.id, 0, "Banned from server", "", get_db());
            }
        }

        if (case_id > 0) {
            std::string appeal_url = "https://wenlock.zapto.org/appeal.html?guild_id=" + std::to_string(guild_id) +
                                     "&case_id=" + std::to_string(case_id) +
                                     "&target_id=" + std::to_string(event.banned.id);
            dpp::message dm;
            dm.set_content(
                "🔨 **You have been banned from " + (event.banning_guild.name.empty() ? "the server" : event.banning_guild.name) + "**\n\n"
                "If you believe this ban was made in error, you may submit a ban appeal here:\n" +
                appeal_url
            );
            bot.direct_message_create(event.banned.id, dm);
        }

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "modlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::red)
            .set_title("User Banned" + (case_id > 0 ? (" (Case #" + std::to_string(case_id) + ")") : ""))
            .set_description("<@" + std::to_string(event.banned.id) + "> (" + event.banned.format_username() + ") was banned from the server.")
            .set_footer(
                dpp::embed_footer()
                .set_text("User ID: " + std::to_string(event.banned.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        if (!event.banned.get_avatar_url().empty()) {
            embed.set_thumbnail(event.banned.get_avatar_url());
        }

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Guild ban remove log 
    bot.on_guild_ban_remove([&bot, &db_mutex](const dpp::guild_ban_remove_t& event) {
        dpp::snowflake guild_id = event.unbanning_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "modlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::green)
            .set_title("User Unbanned")
            .set_description("<@" + std::to_string(event.unbanned.id) + "> (" + event.unbanned.format_username() + ") was unbanned from the server.")
            .set_footer(
                dpp::embed_footer()
                .set_text("User ID: " + std::to_string(event.unbanned.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        if (!event.unbanned.get_avatar_url().empty()) {
            embed.set_thumbnail(event.unbanned.get_avatar_url());
        }

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Guild member remove (kick/leave) log 
    bot.on_guild_member_remove([&bot, &db_mutex](const dpp::guild_member_remove_t& event) {
        dpp::snowflake guild_id = event.guild_id != 0 ? event.guild_id : event.removing_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "modlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::orange)
            .set_title("Member Left / Removed")
            .set_description("<@" + std::to_string(event.removed.id) + "> (" + event.removed.format_username() + ") left or was removed from the server.")
            .set_footer(
                dpp::embed_footer()
                .set_text("User ID: " + std::to_string(event.removed.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        if (!event.removed.get_avatar_url().empty()) {
            embed.set_thumbnail(event.removed.get_avatar_url());
        }

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Guild member add (welcomer) listener 
    bot.on_guild_member_add([&bot, &db_mutex](const dpp::guild_member_add_t& event) {
        dpp::snowflake guild_id = event.adding_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake welcome_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            welcome_channel = get_welcome_channel(guild_id, get_db());
        }
        if (welcome_channel == 0) return;

        std::string username = event.added.get_user() ? event.added.get_user()->format_username() : "New Member";
        std::string avatar_url = event.added.get_user() ? event.added.get_user()->get_avatar_url() : "";

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::sti_blue)
            .set_title("Welcome!")
            .set_description("Welcome <@" + std::to_string(event.added.user_id) + "> (`" + username + "`) to **" + event.adding_guild.name + "**!")
            .set_footer(
                dpp::embed_footer()
                .set_text("User ID: " + std::to_string(event.added.user_id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        if (!avatar_url.empty()) {
            embed.set_thumbnail(avatar_url);
        }

        bot.message_create(dpp::message(welcome_channel, embed));
    });

    // ═════════════════════════════════════════════════════════════════════════
    //  Otherlogs listeners (Guild, Channels, Roles)
    // ═════════════════════════════════════════════════════════════════════════

    //  Guild update log 
    bot.on_guild_update([&bot, &db_mutex](const dpp::guild_update_t& event) {
        dpp::snowflake guild_id = event.updated.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::sti_blue)
            .set_title("Server Settings Updated")
            .set_description("Server settings/info for **" + event.updated.name + "** were modified.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Wenlock Otherlogs")
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Channel create log 
    bot.on_channel_create([&bot, &db_mutex](const dpp::channel_create_t& event) {
        dpp::snowflake guild_id = event.creating_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::green)
            .set_title("Channel Created")
            .set_description("Channel <#" + std::to_string(event.created.id) + "> (`#" + event.created.name + "`) was created.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Channel ID: " + std::to_string(event.created.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Channel update log 
    bot.on_channel_update([&bot, &db_mutex](const dpp::channel_update_t& event) {
        dpp::snowflake guild_id = event.updating_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::yellow)
            .set_title("Channel Updated")
            .set_description("Channel <#" + std::to_string(event.updated.id) + "> (`#" + event.updated.name + "`) settings or permissions were updated.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Channel ID: " + std::to_string(event.updated.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Channel delete log 
    bot.on_channel_delete([&bot, &db_mutex](const dpp::channel_delete_t& event) {
        dpp::snowflake guild_id = event.deleting_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::red)
            .set_title("Channel Deleted")
            .set_description("Channel `#" + event.deleted.name + "` (ID: `" + std::to_string(event.deleted.id) + "`) was deleted.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Channel ID: " + std::to_string(event.deleted.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Role create log 
    bot.on_guild_role_create([&bot, &db_mutex](const dpp::guild_role_create_t& event) {
        dpp::snowflake guild_id = event.creating_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::green)
            .set_title("Role Created")
            .set_description("Role <@&" + std::to_string(event.created.id) + "> (`" + event.created.name + "`) was created.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Role ID: " + std::to_string(event.created.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Role update log 
    bot.on_guild_role_update([&bot, &db_mutex](const dpp::guild_role_update_t& event) {
        dpp::snowflake guild_id = event.updating_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::purple)
            .set_title("Role / Permissions Updated")
            .set_description("Role <@&" + std::to_string(event.updated.id) + "> (`" + event.updated.name + "`) settings or permissions were modified.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Role ID: " + std::to_string(event.updated.id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });

    //  Role delete log 
    bot.on_guild_role_delete([&bot, &db_mutex](const dpp::guild_role_delete_t& event) {
        dpp::snowflake guild_id = event.deleting_guild.id;
        if (guild_id == 0) return;

        dpp::snowflake log_channel = 0;
        {
            std::lock_guard<std::mutex> lock(db_mutex);
            log_channel = get_log_channel(guild_id, "otherlogs", get_db());
        }
        if (log_channel == 0) return;

        dpp::snowflake role_id = event.role_id != 0 ? event.role_id : event.deleted.id;

        dpp::embed embed = dpp::embed()
            .set_color(dpp::colors::red)
            .set_title("Role Deleted")
            .set_description("Role `" + event.deleted.name + "` (ID: `" + std::to_string(role_id) + "`) was deleted.")
            .set_footer(
                dpp::embed_footer()
                .set_text("Role ID: " + std::to_string(role_id))
                .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
            )
            .set_timestamp(time(0));

        bot.message_create(dpp::message(log_channel, embed));
    });
}

