#pragma once
#include "handler.hpp"
#include "integrations/database.hpp"
#include "integrations/gsmarena.hpp"
#include "integrations/phonedb.hpp"
#include "integrations/scraper.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

extern Database& get_db();

inline Command create_search_command() {
    return Command{
        .name = "search",
        .description = "Search for a phone on GSMArena or PhoneDB",
        .parameters = {
            {"query",   {dpp::co_string, "The phone name or model to search for", true}},
            {"scraper", {dpp::co_string, "Scraper to use: gsmarena or phonedb (optional)", false}}
        },
        .handler = [](const dpp::slashcommand_t& event) {
            if (!get_feature(event.command.guild_id, "phone", get_db())) {
                event.reply(dpp::message("❌ The **phone** feature is disabled on this server.").set_flags(dpp::m_ephemeral));
                return;
            }

            std::string phone_query;
            try {
                phone_query = std::get<std::string>(event.get_parameter("query"));
            } catch (...) {
                try {
                    phone_query = std::get<std::string>(event.get_parameter("phone"));
                } catch (...) {}
            }

            if (phone_query.empty()) {
                event.reply("Search query cannot be empty.");
                return;
            }

            std::string scraper_choice;
            try {
                scraper_choice = std::get<std::string>(event.get_parameter("scraper"));
            } catch (...) {}

            for (auto& c : scraper_choice) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            // Acknowledge immediately — web scraping may take several seconds
            event.thinking();

            enum class ScraperSource { None, GSMArena, PhoneDB };
            ScraperSource used_source = ScraperSource::None;

            std::vector<GSMArenaResult> gsm_results;
            std::vector<ScrapedTag> phonedb_results;

            auto do_phonedb_search = [](const std::string& q) -> std::vector<ScrapedTag> {
                auto query_tokens = phonedb_tokenise(q);
                std::vector<ScrapedTag> devices;

                auto filter_devices = [](const std::vector<ScrapedTag>& raw, std::vector<ScrapedTag>& out) {
                    for (const auto& tag : raw) {
                        if (tag.href.find("m=device") == std::string::npos) continue;
                        if (tag.href.find("id=")      == std::string::npos) continue;
                        if (tag.href.find("&d=")      != std::string::npos) continue;
                        if (tag.href.find("?d=")      != std::string::npos) continue;
                        if (tag.title.find("Add this item")      != std::string::npos) continue;
                        if (tag.title.find("detailed datasheet") != std::string::npos) continue;
                        if (tag.title.empty()) continue;

                        bool dup = false;
                        for (const auto& d : out) {
                            if (d.href == tag.href) { dup = true; break; }
                        }
                        if (!dup) out.push_back(tag);
                    }
                };

                for (int page = 0; page < 3; ++page) {
                    int offset = page * 29;
                    auto raw = search_phonedb(q, offset);
                    if (raw.empty()) break;

                    filter_devices(raw, devices);
                    if (!devices.empty()) break;
                }

                if (!devices.empty()) {
                    std::stable_sort(devices.begin(), devices.end(),
                        [&query_tokens](const ScrapedTag& a, const ScrapedTag& b) {
                            return phonedb_relevance_score(a.title, query_tokens) >
                                   phonedb_relevance_score(b.title, query_tokens);
                        }
                    );
                }
                return devices;
            };

            if (scraper_choice == "gsmarena") {
                gsm_results = search_gsmarena(phone_query);
                if (!gsm_results.empty()) used_source = ScraperSource::GSMArena;
            } else if (scraper_choice == "phonedb") {
                phonedb_results = do_phonedb_search(phone_query);
                if (!phonedb_results.empty()) used_source = ScraperSource::PhoneDB;
            } else {
                // With no scraper provided, wenlock will try gsmarena and fallback to phonedb.
                gsm_results = search_gsmarena(phone_query);
                if (!gsm_results.empty()) {
                    used_source = ScraperSource::GSMArena;
                } else {
                    phonedb_results = do_phonedb_search(phone_query);
                    if (!phonedb_results.empty()) {
                        used_source = ScraperSource::PhoneDB;
                    }
                }
            }

            if (used_source == ScraperSource::None) {
                dpp::embed embed = dpp::embed()
                    .set_color(dpp::colors::red)
                    .set_title("Phone Search: " + phone_query)
                    .set_description("No Results")
                    .set_footer(
                        dpp::embed_footer()
                        .set_text("Wenlock")
                        .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                    )
                    .set_timestamp(time(0));
                event.edit_original_response(dpp::message(event.command.channel_id, embed));
                return;
            }

            dpp::component select_menu;
            select_menu.set_type(dpp::cot_selectmenu)
                       .set_id("search_result")
                       .set_placeholder("Select a device to view its specs");

            std::string encoded_query = scraper_url_encode(phone_query);
            std::string source_name;
            std::string search_url;
            size_t limit = 0;

            if (used_source == ScraperSource::GSMArena) {
                source_name = "GSMArena";
                search_url  = "https://www.gsmarena.com/res.php3?sSearch=" + encoded_query;
                limit       = std::min(gsm_results.size(), size_t(25));

                for (size_t i = 0; i < limit; ++i) {
                    std::string label = gsm_results[i].name;
                    if (label.length() > 100) label = label.substr(0, 97) + "...";
                    std::string val = "gsm:" + gsm_results[i].href;
                    if (val.length() > 100) val = val.substr(0, 100);
                    select_menu.add_select_option(dpp::select_option(label, val, "GSMArena"));
                }
            } else {
                source_name = "PhoneDB";
                search_url  = "https://phonedb.net/index.php?m=device&s=list&search_exp=" + encoded_query;
                limit       = std::min(phonedb_results.size(), size_t(25));

                for (size_t i = 0; i < limit; ++i) {
                    std::string device_id;
                    size_t id_pos = phonedb_results[i].href.find("id=");
                    if (id_pos != std::string::npos) {
                        size_t start = id_pos + 3;
                        size_t end = phonedb_results[i].href.find('&', start);
                        device_id = (end == std::string::npos)
                            ? phonedb_results[i].href.substr(start)
                            : phonedb_results[i].href.substr(start, end - start);
                    }
                    if (device_id.empty()) continue;

                    std::string label = phonedb_results[i].title;
                    if (label.length() > 100) label = label.substr(0, 97) + "...";
                    std::string val = "pdb:" + device_id;
                    if (val.length() > 100) val = val.substr(0, 100);
                    select_menu.add_select_option(dpp::select_option(label, val, "PhoneDB"));
                }
            }

            dpp::embed embed = dpp::embed()
                .set_color(dpp::colors::sti_blue)
                .set_title("Phone Search: " + phone_query)
                .set_description("Found **" + std::to_string(limit) + "** result" +
                    (limit == 1 ? "" : "s") + " via **" + source_name + "**. Select a device below to view its specifications.")
                .set_url(search_url)
                .set_footer(
                    dpp::embed_footer()
                    .set_text("Wenlock (" + source_name + ")")
                    .set_icon("https://raw.githubusercontent.com/GxOSS/.github/refs/heads/main/assets/gx_icon_colour_trans.png")
                )
                .set_timestamp(time(0));

            dpp::message msg(event.command.channel_id, embed);
            msg.add_component(
                dpp::component()
                    .set_type(dpp::cot_action_row)
                    .add_component(select_menu)
            );

            event.edit_original_response(msg);
        }
    };
}
