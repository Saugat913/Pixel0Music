// Android/PixelZero native HttpClient backend for ytmcpp (zero libcurl needed — uses Android JNI HTTPS!)
#include "ytmcpp/http.hpp"

#include <pixelzero/base.hpp>

#include <cstdio>

namespace ytmcpp {

HttpClient::HttpClient()
    : user_agent_("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                  "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36") {}

HttpClient::~HttpClient() = default;

HttpResponse HttpClient::get(const std::string& url, const std::vector<std::string>& headers) {
    return perform(url, headers, nullptr);
}

HttpResponse HttpClient::post_json(const std::string& url, const std::string& body,
                                   const std::vector<std::string>& headers) {
    return perform(url, headers, &body);
}

HttpResponse HttpClient::perform(const std::string& url, const std::vector<std::string>& headers,
                                 const std::string* post_body) {
    std::vector<std::string> hdrs = headers;
    bool has_ua = false;
    bool has_ct = false;
    for (const auto& h : hdrs) {
        if (h.rfind("User-Agent:", 0) == 0 || h.rfind("user-agent:", 0) == 0) has_ua = true;
        if (h.rfind("Content-Type:", 0) == 0 || h.rfind("content-type:", 0) == 0) has_ct = true;
    }
    if (!has_ua && !user_agent_.empty()) hdrs.push_back("User-Agent: " + user_agent_);
    if (post_body && !has_ct) hdrs.push_back("Content-Type: application/json");

    auto raw = pixelzero::CacheManager::instance().http_request(url, hdrs, post_body, timeout_s_);
    HttpResponse out;
    out.status = raw.status;
    out.body = std::move(raw.body);
    out.set_cookies = std::move(raw.set_cookies);
    return out;
}

std::string HttpClient::url_encode(const std::string& s) {
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

} // namespace ytmcpp
