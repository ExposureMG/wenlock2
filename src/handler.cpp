#include "handler.hpp"
#include "log.hpp"
#include <vector>

void CommandManager::add_command(Command cmd) {
    commands.emplace(cmd.name, std::move(cmd));
}

void CommandManager::register_commands(dpp::cluster &bot, dpp::snowflake default_guild) {
    std::vector<dpp::slashcommand> bulk_cmds;
    bulk_cmds.reserve(commands.size());

    for (const auto &[name, cmd] : commands) {
        dpp::slashcommand sc(cmd.name, cmd.description, bot.me.id);

        for (const auto &[param_name, param] : cmd.parameters) {
            dpp::command_option opt(param.type, param_name, param.description);
            if (param.required) {
                opt.required = true;
            }
            sc.add_option(opt);
        }

        bulk_cmds.push_back(sc);
    }

    if (bulk_cmds.empty()) return;

    auto callback = [count = bulk_cmds.size(), default_guild](const dpp::confirmation_callback_t& cb) {
        if (cb.is_error()) {
            Log::Error("Failed to bulk-register commands: {}", cb.get_error().message);
        } else {
            Log::Info("Successfully bulk-registered {} commands for {}",
                      count, (default_guild != 0 ? "guild " + default_guild.str() : "global"));
        }
    };

    if (default_guild != 0) {
        bot.guild_bulk_command_create(bulk_cmds, default_guild, callback);
    } else {
        bot.global_bulk_command_create(bulk_cmds, callback);
    }
}

void CommandManager::handle_command(const dpp::slashcommand_t &event) {
    if (const auto it = commands.find(event.command.get_command_name()); it != commands.end()) {
        it->second.handler(event);
    }
}

void CommandManager::reply(const dpp::message &msg, const dpp::slashcommand_t &event) const {
    event.reply(msg);
}