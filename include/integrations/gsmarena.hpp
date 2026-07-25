#pragma once
#include <string>
#include <vector>

// A single result entry from a GSMArena search
struct GSMArenaResult {
    std::string name;   // device name (from <strong>)
    std::string img;    // thumbnail URL (from <img src>)
    std::string href;   // device page slug, e.g. "samsung_galaxy_s24-12345.php"
};

// A single spec field within a device page
struct GSMArenaSpec {
    std::string section;  // spec category, e.g. "Display", "Camera"
    std::string field;    // field name, e.g. "Resolution"
    std::string value;    // field value, e.g. "1080 x 2340 pixels"
};

// Full device information scraped from a device page
struct GSMArenaDevice {
    std::string name;               // device name (h1 title)
    std::string img;                // main device photo URL
    std::string url;                // canonical GSMArena URL
    std::vector<GSMArenaSpec> specs;
};

// Search GSMArena for devices matching a query string.
// Uses smart fetching: direct curl-impersonate first, FlareSolverr if challenged.
std::vector<GSMArenaResult> search_gsmarena(const std::string& query);

// Fetch full device specs from a href slug returned by search_gsmarena.
// e.g. href = "samsung_galaxy_s24-12345.php"
GSMArenaDevice get_gsmarena_device(const std::string& href);
