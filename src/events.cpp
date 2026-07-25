#include "events.hpp"
#include "integrations/database.hpp"
#include "integrations/filter.hpp"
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
            std::string url = "http://wenlock2-server:8080/create-session/" + user_id_str;

            bot.request(url, dpp::m_post, [event](const dpp::http_request_completion_t& res) {
                if (res.status != 200) {
                    event.reply(dpp::message(
                        "❌ Error connecting to server."
                    ).set_flags(dpp::m_ephemeral));
                    return;
                }

                auto json_data = nlohmann::json::parse(res.body);
                std::string captcha_url = json_data["url"];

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
            });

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
            std::string url = "http://wenlock2-server:8080/check-status/" + user_id_str;

            bot.request(url, dpp::m_get,
                [event, role_id = config.role_id, &bot](const dpp::http_request_completion_t& res) {

                if (res.status != 200) {
                    event.reply(dpp::message(
                        "❌ Server communication failure."
                    ).set_flags(dpp::m_ephemeral));
                    return;
                }

                if (res.body == "verified") {
                    bot.guild_member_add_role(
                        event.command.guild_id,
                        event.command.usr.id,
                        role_id
                    );
                    event.reply(dpp::message(
                        "✅ Verification successful! Welcome to the server."
                    ).set_flags(dpp::m_ephemeral));
                } else if (res.body == "pending") {
                    event.reply(dpp::message(
                        "⚠️ You haven't completed the CAPTCHA yet. "
                        "Please finish it using the link provided."
                    ).set_flags(dpp::m_ephemeral));
                } else {
                    event.reply(dpp::message(
                        "❌ No verification session found. Click the button again to retry."
                    ).set_flags(dpp::m_ephemeral));
                }
            });
        }
    });

    //  Select menus 
    bot.on_select_click([](const dpp::select_click_t& event) {

        if (event.custom_id == "test_dropdown") {
            std::string chosen = event.values.empty() ? "none" : event.values[0];
            event.reply(dpp::ir_update_message, "You selected option: " + chosen);

        } else if (event.custom_id == "phonesearch_result") {
            if (event.values.empty()) {
                event.reply(dpp::ir_update_message, "No device selected.");
                return;
            }

            const std::string device_id = event.values[0];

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
}

