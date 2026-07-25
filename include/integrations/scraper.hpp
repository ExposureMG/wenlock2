#pragma once
#include <string>
#include <vector>
#include <map>

// Generic element structure parsed from HTML
struct ScrapedElement {
    std::string text;
    std::map<std::string, std::string> attributes;
};

// Fetches the raw HTML contents of a URL using curl-impersonate (Chrome fingerprint)
std::string scraper_fetch_url(const std::string& url);

// Same as scraper_fetch_url, but routes through FlareSolverr to solve Cloudflare
// Turnstile / JS challenges. Requires FLARESOLVERR_URL env var. Falls back to
// scraper_fetch_url() if the var is not set. Solved cookies are persisted in the
// shared cookie jar so subsequent scraper_fetch_url() calls reuse the clearance.
std::string scraper_fetch_url_bypassed(const std::string& url);

// Returns true if the response HTML looks like a Cloudflare challenge page.
bool scraper_is_cloudflare_challenge(const std::string& html);

// Tries scraper_fetch_url() first. If a Cloudflare challenge is detected in the
// response, automatically falls back to scraper_fetch_url_bypassed(). Solved
// cookies are persisted so future direct fetches on the same domain pass through.
std::string scraper_fetch_url_smart(const std::string& url);

// URL encodes a string using libcurl
std::string scraper_url_encode(const std::string& value);

// Scrapes HTML using an XPath query and extracts the requested attributes + inner text
std::vector<ScrapedElement> scraper_xpath(
    const std::string& html, 
    const std::string& xpath_expr, 
    const std::vector<std::string>& attributes
);
