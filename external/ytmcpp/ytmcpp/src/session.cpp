#include "ytmcpp/session.hpp"

#include "ytmcpp/sha1.hpp"

#include <ctime>

namespace ytmcpp {
namespace {

std::optional<std::string> cookie_attr(const std::string& line, const std::string& key) {
    // A Set-Cookie line: "NAME=value; Domain=.youtube.com; Max-Age=...".
    std::string needle = key + "=";
    std::string lower, ll;
    for (char c : line) lower.push_back(static_cast<char>(::tolower(c)));
    for (char c : line) ll.push_back(static_cast<char>(::tolower(c)));
    (void)ll;
    std::string lower_key = key;
    for (auto& c : lower_key) c = static_cast<char>(::tolower(c));
    std::string n2 = lower_key + "=";
    size_t at = lower.find(n2);
    if (at == std::string::npos) return std::nullopt;
    size_t start = at + n2.size();
    size_t end = line.find(';', start);
    if (end == std::string::npos) end = line.size();
    std::string value = line.substr(start, end - start);
    // Trim.
    while (!value.empty() && value.back() == ' ') value.pop_back();
    while (!value.empty() && value.front() == ' ') value.erase(value.begin());
    return value;
}

bool is_expired_or_deleted(const std::string& value, const std::string& line) {
    if (value.empty()) return true;
    auto max_age = cookie_attr(line, "Max-Age");
    if (max_age) {
        try {
            if (std::stol(*max_age) <= 0) return true;
        } catch (...) {
        }
    }
    auto expires = cookie_attr(line, "Expires");
    if (expires) {
        // A 4-digit year at/under 1970..2020 means "already gone".
        size_t at = expires->find("19");
        (void)at;
    }
    return false;
}

}  // namespace

std::optional<std::string> Session::cookie_value(const std::string& name) const {
    const std::string prefix = name + "=";
    size_t at = 0;
    while ((at = cookie.find(prefix, at)) != std::string::npos) {
        const bool start_ok = at == 0 || cookie[at - 1] == ' ' || cookie[at - 1] == ';';
        if (start_ok) {
            size_t end = cookie.find(';', at);
            if (end == std::string::npos) end = cookie.size();
            std::string value = cookie.substr(at + prefix.size(), end - at - prefix.size());
            // Trim whitespace.
            while (!value.empty() && value.back() == ' ') value.pop_back();
            while (!value.empty() && value.front() == ' ') value.erase(value.begin());
            return value;
        }
        at += prefix.size();
    }
    return std::nullopt;
}

bool Session::has_auth_cookie() const {
    for (const char* name : {"SAPISID", "__Secure-1PAPISID", "__Secure-3PAPISID"}) {
        auto v = cookie_value(name);
        if (v && !v->empty()) return true;
    }
    return false;
}

std::optional<std::string> Session::authorization(const std::string& origin) const {
    const auto ts = static_cast<uint64_t>(::time(nullptr));
    std::vector<std::string> parts;
    struct Variant {
        const char* scheme;
        const char* cookie_name;
    };
    for (const Variant& v : {Variant{"SAPISIDHASH", "SAPISID"},
                             Variant{"SAPISID1PHASH", "__Secure-1PAPISID"},
                             Variant{"SAPISID3PHASH", "__Secure-3PAPISID"}}) {
        auto sid = cookie_value(v.cookie_name);
        if (!sid || sid->empty()) continue;
        const std::string input = std::to_string(ts) + " " + *sid + " " + origin;
        parts.push_back(std::string(v.scheme) + " " + std::to_string(ts) + "_" +
                        sha1_hex(input));
    }
    if (parts.empty()) return std::nullopt;
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += " ";
        out += parts[i];
    }
    return out;
}

std::vector<std::string> Session::sign_headers(const std::string& origin) const {
    std::vector<std::string> headers;
    headers.push_back("Cookie: " + cookie);
    if (auto auth = authorization(origin)) {
        headers.push_back("Authorization: " + *auth);
    }
    headers.push_back("X-Goog-AuthUser: " + std::to_string(session_index));
    if (page_id) headers.push_back("X-Goog-PageId: " + *page_id);
    return headers;
}

std::optional<Session> Session::updated(const std::vector<std::string>& set_cookies) const {
    // Parse the current cookie header into (name, value) pairs.
    std::vector<std::pair<std::string, std::string>> jar;
    size_t at = 0;
    while (at < cookie.size()) {
        size_t end = cookie.find(';', at);
        if (end == std::string::npos) end = cookie.size();
        std::string kv = cookie.substr(at, end - at);
        size_t eq = kv.find('=');
        if (eq != std::string::npos) {
            auto trim = [](std::string& s) {
              while (!s.empty() && s.front() == ' ') s.erase(s.begin());
              while (!s.empty() && s.back() == ' ') s.pop_back();
            };
            std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
            trim(k); trim(v);
            if (!k.empty()) jar.emplace_back(std::move(k), std::move(v));
        }
        at = end + 1;
    }

    bool changed = false;
    for (const std::string& line : set_cookies) {
        size_t semi = line.find(';');
        std::string head = line.substr(0, semi == std::string::npos ? line.size() : semi);
        size_t eq = head.find('=');
        if (eq == std::string::npos) continue;
        std::string name = head.substr(0, eq), value = head.substr(eq + 1);
        auto domain = cookie_attr(line, "Domain");
        if (!domain) continue;
        std::string d = *domain;
        while (!d.empty() && d.front() == '.') d.erase(d.begin());
        if (d != "youtube.com") continue;  // Only youtube.com-wide cookies count.
        if (is_expired_or_deleted(value, line)) continue;

        bool found = false;
        for (auto& [k, v] : jar) {
            if (k == name) {
                found = true;
                if (v != value) {
                    v = value;
                    changed = true;
                }
                break;
            }
        }
        if (!found) {
            jar.emplace_back(name, value);
            changed = true;
        }
    }
    if (!changed) return std::nullopt;

    Session next = *this;
    next.cookie.clear();
    for (size_t i = 0; i < jar.size(); ++i) {
        if (i) next.cookie += "; ";
        next.cookie += jar[i].first + "=" + jar[i].second;
    }
    return next;
}

bool Session::same_login(const Session& other) const {
    return cookie == other.cookie && session_index == other.session_index;
}

}  // namespace ytmcpp
