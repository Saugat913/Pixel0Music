// ytmcpp - a signed-in Google session: the youtube.com cookies plus which
// account/channel they belong to. Mirrors `webmusic.rs` in ytm-rs.
//
// The one non-obvious piece is `SAPISIDHASH` authorization: web InnerTube
// clients authenticate every request with
//     Authorization: SAPISIDHASH <unix-time>_<sha1("<time> <SAPISID> <origin>")>
// where SAPISID is the first-party session cookie (or the __Secure-1PAPISID /
// __Secure-3PAPISID variants, sent as SAPISID1PHASH / SAPISID3PHASH).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ytmcpp {

struct Session {
    /// The full `Cookie:` header value, as a browser would send it to youtube.com.
    std::string cookie;
    /// Which of the account's sessions (X-Goog-AuthUser), usually 0.
    uint32_t session_index = 0;
    /// Brand channel to act as (X-Goog-PageId); nullopt = the account's own channel.
    std::optional<std::string> page_id;
    /// The signed-in browser's visitor ID (sent instead of an anonymous one).
    std::optional<std::string> visitor_data;
    /// The Google account's own ID (from `datasyncId` on a youtube.com page).
    std::optional<std::string> user_id;

    /// Cookie value by name, or nullopt.
    std::optional<std::string> cookie_value(const std::string& name) const;

    /// Whether the session carries a first-party auth cookie at all.
    bool has_auth_cookie() const;

    /// The `Authorization` header value for a request to `origin`
    /// ("https://music.youtube.com" or "https://www.youtube.com"), or nullopt
    /// when no SAPISID-family cookie is present.
    std::optional<std::string> authorization(const std::string& origin) const;

    /// All headers a signed-in request needs: Cookie, Authorization,
    /// X-Goog-AuthUser and (when acting as a brand channel) X-Goog-PageId.
    std::vector<std::string> sign_headers(const std::string& origin) const;

    /// The session with these `Set-Cookie` lines applied, when they change
    /// anything. Only youtube.com-wide cookies count; deletions are ignored
    /// (a revoked session shows up as signed-out answers instead).
    /// Google keeps a session alive by rotating cookies; a client that never
    /// takes the replacements in looks like a stolen copy.
    std::optional<Session> updated(const std::vector<std::string>& set_cookies) const;

    /// Same sign-in, whatever the cookies' age (compares session_index + cookie).
    bool same_login(const Session& other) const;
};

}  // namespace ytmcpp
