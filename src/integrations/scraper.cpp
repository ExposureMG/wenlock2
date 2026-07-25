#include "integrations/scraper.hpp"
#include <dotenv.hpp>
#include <iostream>
#include <cstdlib>
#include <curl/curl.h>
#include <dpp/json.h>
#include <libxml/HTMLparser.h>
#include <libxml/xpath.h>

// curl_easy_impersonate is an extension added by libcurl-impersonate;
// it is not declared in the upstream curl headers.
extern "C" CURLcode curl_easy_impersonate(CURL* handle, const char* target);

// Persistent cookie jar shared across all scraper requests.
static constexpr const char* SCRAPER_COOKIE_JAR = "wenlock_cookies.txt";

// Callback function for libcurl to write received data into a string
static size_t WriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
    size_t totalSize = size * nmemb;
    std::string* s = static_cast<std::string*>(userp);
    s->append(static_cast<char*>(contents), totalSize);
    return totalSize;
}

std::string scraper_fetch_url(const std::string& url) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        std::cerr << "[Scraper] Failed to initialize curl." << std::endl;
        return "";
    }

    // Impersonate Chrome so TLS/HTTP2 fingerprints match a real browser.
    curl_easy_impersonate(curl, "chrome136");

    // Enable persistent cookie jar: load existing cookies and flush new ones
    // after each request. The file is created automatically if it doesn't exist.
    curl_easy_setopt(curl, CURLOPT_COOKIEFILE, SCRAPER_COOKIE_JAR);
    curl_easy_setopt(curl, CURLOPT_COOKIEJAR,  SCRAPER_COOKIE_JAR);

    std::string htmlBuffer;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &htmlBuffer);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        std::cerr << "[Scraper] curl_easy_perform() failed: " << curl_easy_strerror(res) << std::endl;
    }

    curl_easy_cleanup(curl);
    return htmlBuffer;
}

// Injects a list of Netscape-format cookie strings into the persistent jar
// by opening a throw-away curl handle against the cookie engine.
static void scraper_inject_cookies(const std::vector<std::string>& cookie_lines) {
    if (cookie_lines.empty()) return;
    CURL* curl = curl_easy_init();
    if (!curl) return;
    // Activate cookie engine in read+write mode on the shared jar
    curl_easy_setopt(curl, CURLOPT_COOKIEFILE, SCRAPER_COOKIE_JAR);
    curl_easy_setopt(curl, CURLOPT_COOKIEJAR,  SCRAPER_COOKIE_JAR);
    for (const auto& line : cookie_lines) {
        curl_easy_setopt(curl, CURLOPT_COOKIELIST, line.c_str());
    }
    // Flush to disk immediately without performing any request
    curl_easy_setopt(curl, CURLOPT_COOKIELIST, "FLUSH");
    curl_easy_cleanup(curl);
}

// Routes a URL through FlareSolverr to bypass Cloudflare Turnstile / JS challenges.
// Falls back to scraper_fetch_url() if FLARESOLVERR_URL is not set.
std::string scraper_fetch_url_bypassed(const std::string& url) {
    // Resolve FlareSolverr endpoint from env (set by Docker Compose)
    std::string flare_url = dotenv::getenv("FLARESOLVERR_URL");
    if (flare_url.empty()) {
        const char* env_p = std::getenv("FLARESOLVERR_URL");
        if (env_p) flare_url = env_p;
    }
    if (flare_url.empty()) {
        std::cerr << "[Scraper] FLARESOLVERR_URL not set, falling back to direct fetch." << std::endl;
        return scraper_fetch_url(url);
    }

    std::string api_url = flare_url + "/v1";

    // Build JSON request body
    nlohmann::json req = {
        {"cmd",           "request.get"},
        {"url",           url},
        {"maxTimeout",    60000}
    };
    std::string req_body = req.dump();

    CURL* curl = curl_easy_init();
    if (!curl) {
        std::cerr << "[Scraper] Failed to initialize curl for FlareSolverr." << std::endl;
        return "";
    }

    std::string resp_buf;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL,           api_url.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS,    req_body.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER,    headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA,     &resp_buf);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT,       90L);  // FlareSolverr can be slow

    CURLcode res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        std::cerr << "[Scraper] FlareSolverr request failed: " << curl_easy_strerror(res) << std::endl;
        return "";
    }

    // Parse FlareSolverr JSON response
    try {
        auto resp = nlohmann::json::parse(resp_buf);

        if (resp.value("status", "") != "ok") {
            std::cerr << "[Scraper] FlareSolverr error: "
                      << resp.value("message", "unknown") << std::endl;
            return "";
        }

        // Extract page HTML
        std::string html = resp["solution"]["response"].get<std::string>();

        // Persist cookies returned by FlareSolverr into the shared cookie jar.
        // FlareSolverr returns cookies as an array of objects:
        // [{"name":"cf_clearance","value":"...","domain":".example.com",...}]
        std::vector<std::string> cookie_lines;
        if (resp["solution"].contains("cookies")) {
            for (const auto& c : resp["solution"]["cookies"]) {
                // Format: <domain> TRUE <path> <secure> <expiry> <name> <value>
                std::string domain  = c.value("domain",  "");
                std::string path    = c.value("path",    "/");
                bool        secure  = c.value("secure",  false);
                long long   expiry  = c.value("expiry",  0LL);
                std::string name    = c.value("name",    "");
                std::string value   = c.value("value",   "");
                if (name.empty()) continue;

                // Netscape cookie file line format
                std::string line = domain + "\tTRUE\t" + path + "\t"
                    + (secure ? "TRUE" : "FALSE") + "\t"
                    + std::to_string(expiry) + "\t"
                    + name + "\t" + value;
                cookie_lines.push_back(line);
            }
        }
        scraper_inject_cookies(cookie_lines);

        return html;

    } catch (const std::exception& e) {
        std::cerr << "[Scraper] Failed to parse FlareSolverr response: " << e.what() << std::endl;
        return "";
    }
}

// Returns true if the HTML looks like a Cloudflare challenge/Turnstile page
// rather than the actual site content.
bool scraper_is_cloudflare_challenge(const std::string& html) {
    if (html.empty()) return true;
    // Cloudflare challenge pages always contain at least one of these markers
    return html.find("challenge-platform") != std::string::npos ||
           html.find("Just a moment")      != std::string::npos ||
           html.find("cf_chl_opt")         != std::string::npos ||
           html.find("cf-browser-verification") != std::string::npos;
}

// Tries a direct Chrome-fingerprinted fetch first. If the response is a
// Cloudflare challenge, defers to FlareSolverr to solve it. After a successful
// bypass the cf_clearance cookie is persisted in the shared jar, so subsequent
// direct calls on the same domain pass through without needing FlareSolverr again.
std::string scraper_fetch_url_smart(const std::string& url) {
    std::string html = scraper_fetch_url(url);
    if (!scraper_is_cloudflare_challenge(html)) {
        return html;
    }
    std::cerr << "[Scraper] Cloudflare challenge detected, deferring to FlareSolverr: "
              << url << std::endl;
    return scraper_fetch_url_bypassed(url);
}

std::string scraper_url_encode(const std::string& value) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        return value;
    }
    char* encoded = curl_easy_escape(curl, value.c_str(), value.length());
    std::string result = value;
    if (encoded) {
        result = encoded;
        curl_free(encoded);
    }
    curl_easy_cleanup(curl);
    return result;
}

std::vector<ScrapedElement> scraper_xpath(
    const std::string& html, 
    const std::string& xpath_expr, 
    const std::vector<std::string>& attributes
) {
    std::vector<ScrapedElement> results;
    if (html.empty() || xpath_expr.empty()) {
        return results;
    }

    // Parse HTML with libxml2 HTML parser
    htmlDocPtr doc = htmlReadMemory(html.c_str(), html.length(), nullptr, nullptr, HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING);
    if (!doc) {
        std::cerr << "[Scraper] Failed to parse HTML document." << std::endl;
        return results;
    }

    // Initialize XPath context
    xmlXPathContextPtr xpathCtx = xmlXPathNewContext(doc);
    if (!xpathCtx) {
        std::cerr << "[Scraper] Failed to create XPath context." << std::endl;
        xmlFreeDoc(doc);
        return results;
    }

    // Evaluate XPath expression
    xmlXPathObjectPtr xpathObj = xmlXPathEvalExpression(reinterpret_cast<const xmlChar*>(xpath_expr.c_str()), xpathCtx);
    if (!xpathObj) {
        std::cerr << "[Scraper] Failed to evaluate XPath expression: " << xpath_expr << std::endl;
        xmlXPathFreeContext(xpathCtx);
        xmlFreeDoc(doc);
        return results;
    }

    xmlNodeSetPtr nodes = xpathObj->nodesetval;
    if (nodes) {
        for (int i = 0; i < nodes->nodeNr; ++i) {
            xmlNodePtr node = nodes->nodeTab[i];
            ScrapedElement element;
            
            // Extract inner text content
            xmlChar* textProp = xmlNodeGetContent(node);
            if (textProp) {
                element.text = reinterpret_cast<char*>(textProp);
                xmlFree(textProp);
            }

            // Extract requested attributes
            for (const auto& attr : attributes) {
                xmlChar* attrVal = xmlGetProp(node, reinterpret_cast<const xmlChar*>(attr.c_str()));
                if (attrVal) {
                    element.attributes[attr] = reinterpret_cast<char*>(attrVal);
                    xmlFree(attrVal);
                }
            }

            results.push_back(element);
        }
    }

    // Cleanup resources
    xmlXPathFreeObject(xpathObj);
    xmlXPathFreeContext(xpathCtx);
    xmlFreeDoc(doc);

    return results;
}
