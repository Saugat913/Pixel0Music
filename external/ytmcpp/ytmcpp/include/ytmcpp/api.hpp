// ytmcpp - the InnerTube transport, as `ytmapi.rs` in ytm-rs: request context,
// anonymous or signed-in headers, visitor data, the current web client version,
// and the retry behaviour YouTube's flakiness demands.
#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <stdexcept>
#include <string>

#include "ytmcpp/http.hpp"
#include "ytmcpp/session.hpp"

namespace ytmcpp {

/// An InnerTube client profile. ytm-rs talks to the same /youtubei/v1 endpoints
/// as several different official clients; which one you claim changes what the
/// server will give you (streams, lyrics, queues - see the guide's client matrix).
struct ClientProfile {
    std::string name;       ///< `clientName` ("WEB_REMIX", "VISIONOS", ...)
    std::string id;         ///< `X-YouTube-Client-Name` ("67", "101", ...)
    std::string version;    ///< `clientVersion` / `X-YouTube-Client-Version`
    std::string user_agent;
    std::string model;      ///< `deviceModel` (empty: none)
    std::string os;         ///< `osName` (empty: none)
    std::string os_version; ///< `osVersion` (empty: none)
    std::string origin;     ///< Which host to post to.
};

/// music.youtube.com's web client. Version is scraped at runtime (see Api::bootstrap).
ClientProfile web_remix();
/// youtube.com's plain web client (used for a few youtube.com-only endpoints).
ClientProfile web_youtube();
/// visionOS: /player returns plain, unciphered stream URLs - no PO token needed.
/// Mirrors yt-dlp's `visionos` client; update alongside yt-dlp.
ClientProfile visionos();
/// iOS "YouTube Producer": plays Made-for-Kids songs that visionOS refuses.
ClientProfile ios_producer();
/// ANDROID_VR: /next returns an album's songs (web clients return music videos).
ClientProfile android_vr();
/// ANDROID_MUSIC: /browse of a Lyrics tab returns each line's timestamp.
ClientProfile android_music();

/// Everything that can go wrong in an API call.
class Error : public std::runtime_error {
public:
    enum class Kind {
        Network,      ///< Transport failure (offline, timeout).
        Http,        ///< Non-2xx answer. `status` set, message may hold error.message.
        Refused,     ///< /player playabilityStatus != OK. `playability` set.
        Unavailable, ///< music.youtube.com's "not available in your area" stub.
        BotCheck,    ///< Google's bot check page.
        NotSignedIn, ///< A signed-in call without a session.
        Parse,      ///< The response isn't in a shape we recognise.
    };

    Kind kind;
    int status = 0;
    std::string playability;  ///< For Kind::Refused: e.g. "LOGIN_REQUIRED".

    Error(Kind k, const std::string& msg, int status_ = 0, const std::string& pl = "")
        : std::runtime_error(msg), kind(k), status(status_), playability(pl) {}
};

/// The scraped web context: client version + visitor data, cached like ytm-rs
/// caches `ytmapi.json` (re-read about once a day).
struct WebContext {
    std::string client_version;
    std::string visitor_data;
    int64_t read_at = 0;  ///< Unix seconds.
};

class Api {
public:
    /// `cache_dir`: where the scraped client version / visitor ID are cached.
    /// Empty string: no disk cache.
    Api(HttpClient& http, const std::string& cache_dir = "");

    /// Settings applied to every request context (hl = interface language,
    /// gl = country; both matter for what content comes back).
    void set_locale(const std::string& hl, const std::string& gl);
    void set_timezone(const std::string& tz, int32_t utc_offset_minutes);
    void set_restricted_mode(bool on);
    void set_session(const std::optional<Session>& session);
    const std::optional<Session>& session() const { return session_; }

    /// Reads music.youtube.com and extracts the live client version and a
    /// visitor ID (ytcfg `INNERTUBE_CLIENT_VERSION` / `VISITOR_DATA` or the
    /// `__Secure-YEC` cookie). Falls back to a known-good version. Safe to
    /// call repeatedly; re-reads only when older than `max_age_seconds`.
    bool bootstrap(int64_t max_age_seconds = 24 * 3600);

    /// An anonymous visitor ID, bootstrapping if needed.
    std::string visitor_data();

    /// POST `body` to /youtubei/v1/<endpoint> on music.youtube.com. `auth`:
    /// as the signed-in account when there is one, otherwise anonymously.
    nlohmann::json call(const std::string& endpoint, nlohmann::json body, bool auth = false);

    /// Like `call`, but a signed-in session is required.
    nlohmann::json call_signed_in(const std::string& endpoint, nlohmann::json body);

    /// POST to youtube.com's /youtubei/v1 as the plain WEB client, signed in -
    /// for the few endpoints only youtube.com answers.
    nlohmann::json call_youtube_signed_in(const std::string& endpoint, nlohmann::json body);

    /// POST /player as `client`. `visitor`: optional visitor ID; `with_auth`: attach signed-in cookies/SAPISIDHASH.
    nlohmann::json player(const ClientProfile& client, const std::string& video_id,
                          const std::string& visitor, bool with_auth = false);

    /// The InnerTube `context` object every request body carries.
    /// ytm-rs sends exactly these fields for WEB_REMIX.
    nlohmann::json make_context(const ClientProfile& client) const;

private:
    nlohmann::json call_once(const std::string& origin, const ClientProfile& client,
                             const std::string& endpoint, const nlohmann::json& body,
                             bool signed_in, bool fresh_web);

    void take_in_set_cookies(const std::vector<std::string>& set_cookies);

    HttpClient& http_;
    std::string cache_file_;
    WebContext web_;
    std::optional<Session> session_;
    std::string hl_ = "en", gl_ = "US";
    std::string tz_ = "UTC";
    int32_t tz_offset_ = 0;
    bool restricted_ = false;
};

}  // namespace ytmcpp
