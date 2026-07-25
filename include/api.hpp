#pragma once
#include "integrations/database.hpp"
#include <dpp/dpp.h>
#include <mutex>

// Launch the HTTP dashboard API server on port 8081 (or API_PORT)
void start_api_server(dpp::cluster& bot, Database& db, std::mutex& db_mutex);

// Stop the HTTP dashboard API server
void stop_api_server();
