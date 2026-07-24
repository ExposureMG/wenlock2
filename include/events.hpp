#pragma once
#include "handler.hpp"
#include <dpp/dpp.h>
#include <mutex>

// Register all normal-mode bot event listeners onto `bot`.
// Call this only when running in normal (non-register, non-clear) mode.
void register_events(dpp::cluster& bot, CommandManager& cmd_manager,
                     std::mutex& db_mutex);
