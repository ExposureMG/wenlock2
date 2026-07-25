#include "integrations/gsmarena.hpp"
#include "integrations/scraper.hpp"
#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>
#include <libxml/HTMLparser.h>
#include <libxml/xpath.h>

static const std::string GSMARENA_BASE = "https://www.gsmarena.com";

static std::string gsmarena_trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

// Encode a search query for GSMArena: spaces → '+', everything else verbatim.
// GSMArena's search endpoint uses application/x-www-form-urlencoded '+' style.
static std::string gsmarena_query_encode(const std::string& q) {
    std::string result;
    result.reserve(q.size());
    for (char c : q) {
        result += (c == ' ') ? '+' : c;
    }
    return result;
}

// Helper: get inner text from the first node matched by an XPath expression
// evaluated relative to ctx->node (must be set before calling).
static std::string node_text(xmlXPathContextPtr ctx, const char* xpath) {
    xmlXPathObjectPtr obj = xmlXPathEvalExpression(BAD_CAST xpath, ctx);
    std::string result;
    if (obj && obj->nodesetval && obj->nodesetval->nodeNr > 0) {
        xmlChar* text = xmlNodeGetContent(obj->nodesetval->nodeTab[0]);
        if (text) {
            result = gsmarena_trim(reinterpret_cast<char*>(text));
            xmlFree(text);
        }
    }
    if (obj) xmlXPathFreeObject(obj);
    return result;
}

// Helper: get a named attribute from the first node matched by an XPath expression.
static std::string node_attr(xmlXPathContextPtr ctx, const char* xpath, const char* attr) {
    xmlXPathObjectPtr obj = xmlXPathEvalExpression(BAD_CAST xpath, ctx);
    std::string result;
    if (obj && obj->nodesetval && obj->nodesetval->nodeNr > 0) {
        xmlChar* val = xmlGetProp(obj->nodesetval->nodeTab[0], BAD_CAST attr);
        if (val) {
            result = reinterpret_cast<char*>(val);
            xmlFree(val);
        }
    }
    if (obj) xmlXPathFreeObject(obj);
    return result;
}

// Parse the specs table from a GSMArena device page using libxml2 DOM traversal.
// Each <tr> in <tbody> is either a section header (<th>) or a spec row
// (<td class=ttl> = field name, <td class=nfo> = field value).
static std::vector<GSMArenaSpec> gsmarena_parse_specs(const std::string& html) {
    std::vector<GSMArenaSpec> specs;

    htmlDocPtr doc = htmlReadMemory(html.c_str(), static_cast<int>(html.size()),
                                    nullptr, nullptr,
                                    HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING);
    if (!doc) return specs;

    xmlXPathContextPtr ctx = xmlXPathNewContext(doc);
    if (!ctx) { xmlFreeDoc(doc); return specs; }

    xmlXPathObjectPtr trObj = xmlXPathEvalExpression(BAD_CAST "//tbody//tr", ctx);
    if (!trObj) { xmlXPathFreeContext(ctx); xmlFreeDoc(doc); return specs; }

    xmlNodeSetPtr trNodes = trObj->nodesetval;
    std::string current_section;

    if (trNodes) {
        for (int i = 0; i < trNodes->nodeNr; ++i) {
            ctx->node = trNodes->nodeTab[i];

            // Section header row: contains a <th>
            xmlXPathObjectPtr thObj = xmlXPathEvalExpression(BAD_CAST "th", ctx);
            bool has_th = thObj && thObj->nodesetval && thObj->nodesetval->nodeNr > 0;
            if (has_th) {
                xmlChar* text = xmlNodeGetContent(thObj->nodesetval->nodeTab[0]);
                if (text) {
                    current_section = gsmarena_trim(reinterpret_cast<char*>(text));
                    xmlFree(text);
                }
                xmlXPathFreeObject(thObj);
                continue;
            }
            if (thObj) xmlXPathFreeObject(thObj);

            // Spec row: contains td[@class='ttl'] and td[@class='nfo']
            std::string field = node_text(ctx, "td[@class='ttl']");
            std::string value = node_text(ctx, "td[@class='nfo']");
            if (!field.empty()) {
                specs.push_back({current_section, field, value});
            }
        }
    }

    xmlXPathFreeObject(trObj);
    xmlXPathFreeContext(ctx);
    xmlFreeDoc(doc);
    return specs;
}

// ─── Public API ──────────────────────────────────────────────────────────────

std::vector<GSMArenaResult> search_gsmarena(const std::string& query) {
    std::string url = GSMARENA_BASE + "/res.php3?sSearch=" + gsmarena_query_encode(query);
    std::string html = scraper_fetch_url_smart(url);

    std::vector<GSMArenaResult> results;
    if (html.empty()) return results;

    // Each search result is an <a href="..."> containing <img src="..."> and
    // <strong>Device Name</strong>.  We run three parallel XPaths and zip by index.
    auto links = scraper_xpath(html, "//a[img and strong]",      {"href"});
    auto imgs  = scraper_xpath(html, "//a[img and strong]/img",  {"src"});
    auto names = scraper_xpath(html, "//a[img and strong]/strong", {});

    size_t count = std::min({links.size(), imgs.size(), names.size()});
    results.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        GSMArenaResult r;
        r.href = links[i].attributes.count("href") ? links[i].attributes.at("href") : "";
        r.img  = imgs[i].attributes.count("src")   ? imgs[i].attributes.at("src")   : "";
        r.name = gsmarena_trim(names[i].text);
        if (!r.name.empty()) {
            results.push_back(std::move(r));
        }
    }
    return results;
}

GSMArenaDevice get_gsmarena_device(const std::string& href) {
    GSMArenaDevice device;
    device.url = GSMARENA_BASE + "/" + href;

    std::string html = scraper_fetch_url_smart(device.url);
    if (html.empty()) return device;

    // Device name from the page title heading
    auto titles = scraper_xpath(html, "//h1[@class='specs-phone-name-title']", {});
    if (!titles.empty()) {
        device.name = gsmarena_trim(titles[0].text);
    }

    // Main device photo
    auto photos = scraper_xpath(html, "//div[contains(@class,'specs-photo-main')]//img", {"src"});
    if (!photos.empty() && photos[0].attributes.count("src")) {
        device.img = photos[0].attributes.at("src");
    }

    // Full specs table
    device.specs = gsmarena_parse_specs(html);

    return device;
}
