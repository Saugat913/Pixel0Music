#include "ytmcpp/api.hpp"

#include <chrono>
#include <fstream>
#include <thread>

namespace ytmcpp {
namespace {

// Kept current with ytm-rs / yt-dlp. Used until the live one is scraped.
constexpr const char* FALLBACK_WEB_VERSION = "1.20261006.10.00";
constexpr const char* WEB_YOUTUBE_VERSION = "2.20251120.01.00";

// The consent cookie that makes anonymous requests get content, not a consent page.
constexpr const char* CONSENT_COOKIE = "SOCS=CAISAiAD";

/// The text between `start` and the next `end` in `s` (ytm-rs's `between`).
std::optional<std::string> between(const std::string& s, const std::string& start,
                                   const std::string& end) {
    size_t i = s.find(start);
    if (i == std::string::npos) return std::nullopt;
    i += start.size();
    size_t j = s.find(end, i);
    if (j == std::string::npos) return std::nullopt;
    return s.substr(i, j - i);
}

bool looks_like_region_stub(const std::string& html) {
    std::string lower;
    for (char c : html) lower.push_back(static_cast<char>(::tolower(c)));
    return lower.find("available in your country") != std::string::npos ||
           lower.find("available in your area") != std::string::npos;
}

bool looks_like_bot_check(const std::string& html) {
    std::string lower;
    for (char c : html) lower.push_back(static_cast<char>(::tolower(c)));
    return lower.find("google.com/sorry") != std::string::npos ||
           lower.find("unusual traffic") != std::string::npos ||
           lower.find("recaptcha") != std::string::npos;
}

int64_t unix_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

/// Small backoff jitter so parallel retries don't line up (ytm-rs does the same).
int64_t jitter_ms() { return unix_seconds() % 300; }

}  // namespace

ClientProfile web_remix() {
    ClientProfile c;
    c.name = "WEB_REMIX";
    c.id = "67";
    c.version = FALLBACK_WEB_VERSION;
    c.origin = "https://music.youtube.com";
    c.user_agent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36";
    return c;
}

ClientProfile web_youtube() {
    ClientProfile c = web_remix();
    c.name = "WEB";
    c.id = "1";
    c.version = WEB_YOUTUBE_VERSION;
    c.origin = "https://www.youtube.com";
    return c;
}

ClientProfile visionos() {
    // Mirrors yt-dlp's `visionos` client; update alongside yt-dlp.
    ClientProfile c;
    c.name = "VISIONOS";
    c.id = "101";
    c.version = "1.02";
    c.origin = "https://www.youtube.com";
    c.user_agent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 "
                   "(KHTML, like Gecko) Version/26.0 Safari/605.1.15";
    c.model = "RealityDevice17,1";
    c.os = "visionOS";
    c.os_version = "26.5.23O471";
    return c;
}

ClientProfile ios_producer() {
    ClientProfile c;
    c.name = "IOS_PRODUCER";
    c.id = "92";
    c.version = "0.147.945";
    c.origin = "https://youtubei.googleapis.com";
    c.user_agent = "com.google.ios.youtubeproducer/0.147.945 "
                   "(iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)";
    c.model = "iPhone16,2";
    c.os = "iPhone";
    c.os_version = "18.3.2.22D82";
    return c;
}

ClientProfile android_vr() {
    ClientProfile c;
    c.name = "ANDROID_VR";
    c.id = "28";
    c.version = "1.73.21";
    c.origin = "https://youtubei.googleapis.com";
    c.user_agent = "com.google.android.apps.youtube.vr.pico/1.73.21 "
                   "(Linux; U; Android 10; A8110 Build/QKQ1) gzip";
    c.model = "A8110";
    c.os = "Android";
    c.os_version = "10";
    return c;
}

ClientProfile android_music() {
    ClientProfile c;
    c.name = "ANDROID_MUSIC";
    c.id = "21";
    c.version = "9.50.51";
    c.origin = "https://music.youtube.com";
    c.user_agent = "com.google.android.apps.youtube.music/9.50.51 (Linux; U; Android 14) gzip";
    return c;
}

Api::Api(HttpClient& http, const std::string& cache_dir) : http_(http) {
    if (!cache_dir.empty()) {
        cache_file_ = cache_dir + "/ytmcpp-web.json";
        std::ifstream in(cache_file_);
        if (in) {
            try {
                nlohmann::json j;
                in >> j;
                web_.client_version = j.value("version", "");
                web_.visitor_data = j.value("visitor_data", "");
                web_.read_at = j.value("read_at", static_cast<int64_t>(0));
            } catch (...) {
            }
        }
    }
}

void Api::set_locale(const std::string& hl, const std::string& gl) {
    hl_ = hl;
    gl_ = gl;
}

void Api::set_timezone(const std::string& tz, int32_t utc_offset_minutes) {
    tz_ = tz;
    tz_offset_ = utc_offset_minutes;
}

void Api::set_restricted_mode(bool on) { restricted_ = on; }

void Api::set_session(const std::optional<Session>& session) { session_ = session; }

bool Api::bootstrap(int64_t max_age_seconds) {
    const bool stale = web_.visitor_data.empty() ||
                       (unix_seconds() - web_.read_at) > max_age_seconds;
    if (!stale && !web_.client_version.empty()) return true;

    ClientProfile web = web_remix();
    HttpResponse resp = http_.get(web.origin, {
                                                  "User-Agent: " + web.user_agent,
                                                  "Cookie: " + std::string(CONSENT_COOKIE),
                                                  "Accept-Language: en",
                                              });
    if (!resp.ok() && resp.status != 0)
        throw Error(Error::Kind::Http, "reading music.youtube.com: HTTP " +
                                           std::to_string(resp.status), resp.status);
    if (resp.status == 0) throw Error(Error::Kind::Network, "reading music.youtube.com");

    const std::string& html = resp.body;
    // The full page carries the ytcfg; a short page is the "not available" stub,
    // a consent page, or Google's bot check.
    if (html.find("\"INNERTUBE_CONTEXT_GL\"") == std::string::npos && html.size() < 100000) {
        if (looks_like_bot_check(html))
            throw Error(Error::Kind::BotCheck, "Google's bot check stopped the page");
        if (looks_like_region_stub(html))
            throw Error(Error::Kind::Unavailable,
                        "YouTube Music is not available in this region");
        throw Error(Error::Kind::Parse, "music.youtube.com sent a short page");
    }

    auto visitor = between(html, "\"VISITOR_DATA\":\"", "\"");
    if (!visitor) {
        for (const std::string& line : resp.set_cookies) {
            if (line.rfind("__Secure-YEC=", 0) == 0) {
                size_t semi = line.find(';');
                visitor = line.substr(14, semi == std::string::npos ? std::string::npos
                                                                     : semi - 14);
                break;
            }
        }
    }
    auto version = between(html, "\"INNERTUBE_CLIENT_VERSION\":\"", "\"");
    if (!version) version = between(html, "\"INNERTUBE_CONTEXT_CLIENT_VERSION\":\"", "\"");

    web_.client_version = version.value_or(FALLBACK_WEB_VERSION);
    web_.visitor_data = visitor.value_or("");
    web_.read_at = unix_seconds();

    if (!cache_file_.empty()) {
        std::ofstream out(cache_file_);
        if (out) {
            nlohmann::json j = {{"version", web_.client_version},
                                {"visitor_data", web_.visitor_data},
                                {"read_at", web_.read_at}};
            out << j.dump();
        }
    }
    return !web_.visitor_data.empty();
}

std::string Api::visitor_data() {
    if (web_.visitor_data.empty()) bootstrap();
    if (!web_.visitor_data.empty()) return web_.visitor_data;
    // The page gave none: any anonymous call brings one back in its
    // responseContext (ytm-rs uses an empty search suggestion for this).
    nlohmann::json v = call("music/get_search_suggestions", {{"input", ""}}, false);
    std::string got = v.value(nlohmann::json::json_pointer("/responseContext/visitorData"),
                              std::string(""));
    if (!got.empty()) {
        web_.visitor_data = got;
        web_.read_at = unix_seconds();
        return got;
    }
    throw Error(Error::Kind::Parse, "couldn't get a YouTube visitor ID");
}

nlohmann::json Api::make_context(const ClientProfile& client) const {
    // Signed in, the account's own visitor ID goes out, as the site's requests do.
    std::string visitor = web_.visitor_data;
    if (session_ && session_->visitor_data) visitor = *session_->visitor_data;

    nlohmann::json ctx = {
        {"client",
         {
             {"clientName", client.name},
             {"clientVersion", client.version},
             {"platform", "DESKTOP"},
             {"originalUrl", client.origin},
             {"visitorData", visitor},
             {"hl", hl_},
             {"gl", gl_},
             {"timeZone", tz_},
             {"utcOffsetMinutes", tz_offset_},
             {"userAgent", client.user_agent},
         }},
        {"request", {{"useSsl", true}}},
        {"user", {{"lockedSafetyMode", false}}},
    };
    if (restricted_) ctx["user"]["enableSafetyMode"] = true;
    if (!client.model.empty()) {
        ctx["client"]["deviceMake"] = client.model == "A8110" ? "Pico" : "Apple";
        ctx["client"]["deviceModel"] = client.model;
        ctx["client"]["osName"] = client.os;
        ctx["client"]["osVersion"] = client.os_version;
    }
    return ctx;
}

void Api::take_in_set_cookies(const std::vector<std::string>& set_cookies) {
    if (!session_ || set_cookies.empty()) return;
    if (auto next = session_->updated(set_cookies)) session_ = next;
}

nlohmann::json Api::call(const std::string& endpoint, nlohmann::json body, bool auth) {
    const bool signed_in = auth && session_.has_value();
    ClientProfile web = web_remix();
    web.version = web_.client_version;
    try {
        return call_once(web.origin, web, endpoint, body, signed_in, false);
    } catch (const Error& e) {
        // Anonymous: YouTube refuses the odd request (403/429/5xx) at random, and
        // a 400 says the visitor ID / client version look stale. Retry a few times,
        // reading a fresh context only when it does (ytm-rs: 500 ms, 1.5 s, 3 s).
        const bool retryable =
            e.kind == Error::Kind::Network ||
            (e.kind == Error::Kind::Http &&
             (e.status == 400 || e.status == 403 || e.status == 429 || e.status >= 500));
        if (signed_in || !retryable) throw;

        Error last = e;
        const int waits_ms[3] = {500, 1500, 3000};
        for (int i = 0; i < 3; ++i) {
            const bool stale = last.kind == Error::Kind::Http && last.status == 400;
            const bool fresh = stale || i == 2;
            std::this_thread::sleep_for(
                std::chrono::milliseconds(waits_ms[i] + jitter_ms()));
            try {
                return call_once(web.origin, web, endpoint, body, false, fresh);
            } catch (const Error& again) {
                last = again;
                const bool again_retryable =
                    again.kind == Error::Kind::Network ||
                    (again.kind == Error::Kind::Http &&
                     (again.status == 400 || again.status == 403 || again.status == 429 ||
                      again.status >= 500));
                if (!again_retryable) throw;
            }
        }
        throw last;
    }
}

nlohmann::json Api::call_signed_in(const std::string& endpoint, nlohmann::json body) {
    if (!session_) throw Error(Error::Kind::NotSignedIn, "sign in first");
    ClientProfile web = web_remix();
    web.version = web_.client_version;
    try {
        return call_once(web.origin, web, endpoint, body, true, false);
    } catch (const Error& e) {
        // Signed-in: retry only a bare 403 (throttling) or 502/503/504,
        // 700 ms / 2 s / 4 s apart, as ytm-rs and yt-dlp do.
        const bool retryable = e.kind == Error::Kind::Http &&
                               (e.status == 403 || (e.status >= 502 && e.status <= 504));
        if (!retryable) throw;
        Error last = e;
        const int waits_ms[3] = {700, 2000, 4000};
        for (int i = 0; i < 3; ++i) {
            std::this_thread::sleep_for(
                std::chrono::milliseconds(waits_ms[i] + jitter_ms()));
            try {
                return call_once(web.origin, web, endpoint, body, true, false);
            } catch (const Error& again) {
                last = again;
            }
        }
        throw last;
    }
}

nlohmann::json Api::call_youtube_signed_in(const std::string& endpoint, nlohmann::json body) {
    if (!session_) throw Error(Error::Kind::NotSignedIn, "sign in first");
    ClientProfile web = web_youtube();
    body["context"]["client"] = {
        {"clientName", web.name},
        {"clientVersion", web.version},
        {"hl", hl_},
        {"gl", gl_},
    };
    return call_once(web.origin, web, endpoint, body, true, false);
}

nlohmann::json Api::call_once(const std::string& origin, const ClientProfile& client,
                              const std::string& endpoint, const nlohmann::json& body,
                              bool signed_in, bool fresh_web) {
    if (fresh_web) bootstrap(0);

    std::string visitor = web_.visitor_data;
    if (signed_in && session_->visitor_data) visitor = *session_->visitor_data;
    if (visitor.empty()) {
        try {
            visitor = visitor_data();
        } catch (...) {
        }
    }

    nlohmann::json payload = body;
    payload["context"] = make_context(client);
    if (client.name == "WEB_REMIX")
        payload["context"]["client"]["clientVersion"] = web_.client_version;

    std::vector<std::string> headers = {
        "User-Agent: " + client.user_agent,
        "Origin: " + origin,
        "X-Origin: " + origin,
        "Referer: " + origin + "/",
        "X-YouTube-Client-Name: " + client.id,
        "X-YouTube-Client-Version: " + client.version,
    };
    if (!visitor.empty()) headers.push_back("X-Goog-Visitor-Id: " + visitor);
    if (signed_in) {
        auto sign = session_->sign_headers(origin);
        headers.insert(headers.end(), sign.begin(), sign.end());
    } else if (client.name == "WEB_REMIX" || client.name == "WEB") {
        headers.push_back("Cookie: " + std::string(CONSENT_COOKIE));
    }

    const std::string url = origin + "/youtubei/v1/" + endpoint + "?prettyPrint=false";
    HttpResponse resp = http_.post_json(url, payload.dump(), headers);
    if (signed_in) take_in_set_cookies(resp.set_cookies);

    if (resp.status == 0)
        throw Error(Error::Kind::Network, "POST " + endpoint + ": no answer");
    if (!resp.ok()) {
        std::string msg;
        try {
            nlohmann::json err = nlohmann::json::parse(resp.body);
            msg = err.value(nlohmann::json::json_pointer("/error/message"), std::string(""));
        } catch (...) {
        }
        // A bot-check page can come back on any call, not only the bootstrap.
        if (looks_like_bot_check(resp.body))
            throw Error(Error::Kind::BotCheck, "Google's bot check stopped " + endpoint);
        throw Error(Error::Kind::Http,
                    "POST " + endpoint + ": HTTP " + std::to_string(resp.status) +
                        (msg.empty() ? "" : ": " + msg),
                    resp.status);
    }

    nlohmann::json answer;
    try {
        answer = nlohmann::json::parse(resp.body);
    } catch (...) {
        throw Error(Error::Kind::Parse, "POST " + endpoint + ": answer wasn't JSON");
    }

    // Keep the visitor ID an anonymous call was given when the page gave none.
    if (!signed_in && web_.visitor_data.empty()) {
        std::string got =
            answer.value(nlohmann::json::json_pointer("/responseContext/visitorData"),
                         std::string(""));
        if (!got.empty()) {
            web_.visitor_data = got;
            web_.read_at = unix_seconds();
        }
    }
    return answer;
}

nlohmann::json Api::player(const ClientProfile& client, const std::string& video_id,
                           const std::string& visitor, bool with_auth) {
    nlohmann::json ctx;
    nlohmann::json c = {
        {"clientName", client.name},
        {"clientVersion", client.version},
        {"userAgent", client.user_agent},
        {"hl", hl_},
        {"gl", gl_},
    };
    if (!visitor.empty()) c["visitorData"] = visitor;
    if (!client.model.empty()) {
        c["deviceMake"] = client.model == "A8110" ? "Pico" : "Apple";
        c["deviceModel"] = client.model;
        c["osName"] = client.os;
        c["osVersion"] = client.os_version;
    }
    ctx["client"] = c;

    nlohmann::json body = {
        {"context", ctx},
        {"videoId", video_id},
        {"contentCheckOk", true},
        {"racyCheckOk", true},
    };

    std::vector<std::string> headers = {
        "User-Agent: " + client.user_agent,
        "X-YouTube-Client-Name: " + client.id,
        "X-YouTube-Client-Version: " + client.version,
    };
    if (!visitor.empty()) headers.push_back("X-Goog-Visitor-Id: " + visitor);
    if (client.origin == "https://www.youtube.com")
        headers.push_back("Origin: https://www.youtube.com");
    if (with_auth && session_.has_value()) {
        auto sign = session_->sign_headers(client.origin);
        headers.insert(headers.end(), sign.begin(), sign.end());
    }

    const std::string url = client.origin + "/youtubei/v1/player?prettyPrint=false";
    HttpResponse resp = http_.post_json(url, body.dump(), headers);
    if (resp.status == 0) throw Error(Error::Kind::Network, "player: no answer");
    if (!resp.ok())
        throw Error(Error::Kind::Http, "player: HTTP " + std::to_string(resp.status),
                    resp.status);

    nlohmann::json answer;
    try {
        answer = nlohmann::json::parse(resp.body);
    } catch (...) {
        throw Error(Error::Kind::Parse, "player: answer wasn't JSON");
    }
    const std::string status =
        answer.value(nlohmann::json::json_pointer("/playabilityStatus/status"),
                     std::string("?"));
    if (status != "OK") {
        const std::string reason =
            answer.value(nlohmann::json::json_pointer("/playabilityStatus/reason"),
                         std::string("no reason given"));
        throw Error(Error::Kind::Refused, status + ": " + reason, 0, status);
    }
    return answer;
}

}  // namespace ytmcpp
