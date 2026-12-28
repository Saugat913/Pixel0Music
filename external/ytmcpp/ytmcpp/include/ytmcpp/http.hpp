// ytmcpp - minimal synchronous HTTP client on top of libcurl.
//
// Mirrors what ytm-rs needs from reqwest: GET / POST-JSON with arbitrary
// headers, the response body, the status code, and every `Set-Cookie` header
// (Google rotates session cookies in ordinary responses, and a client that
// never takes the new ones in is treated as stolen).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ytmcpp {

struct HttpResponse {
    long status = 0;                       ///< HTTP status code (0 = transport failure).
    std::string body;                      ///< Response body.
    std::vector<std::string> set_cookies;  ///< Every `Set-Cookie` header, verbatim.

    bool ok() const { return status >= 200 && status < 300; }
};

/// One instance is safe to use from a single thread; make one per thread,
/// or guard it. Holds no global state beyond curl_global_init/cleanup.
class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    /// Optional HTTP(S) proxy, e.g. "socks5h://127.0.0.1:9050" (DNS through it).
    void set_proxy(const std::string& proxy) { proxy_ = proxy; }

    /// Per-request timeout in seconds (ytm-rs uses 15 s for API calls, 8 for /player).
    void set_timeout(long seconds) { timeout_s_ = seconds; }

    /// The user agent sent when a request adds no explicit `User-Agent` header.
    /// Defaults to a desktop Chrome UA, as the WEB_REMIX client sends.
    void set_user_agent(const std::string& ua) { user_agent_ = ua; }

    HttpResponse get(const std::string& url,
                      const std::vector<std::string>& headers = {});

    HttpResponse post_json(const std::string& url, const std::string& body,
                           const std::vector<std::string>& headers = {});

    /// Percent-encode for query strings (not needed for JSON bodies).
    static std::string url_encode(const std::string& s);

private:
    HttpResponse perform(const std::string& url, const std::vector<std::string>& headers,
                         const std::string* post_body);

    std::string proxy_;
    std::string user_agent_;
    long timeout_s_ = 15;
};

}  // namespace ytmcpp
