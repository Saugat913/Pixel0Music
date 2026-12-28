#include "ytmcpp/http.hpp"

#include <curl/curl.h>

#include <cctype>
#include <mutex>

namespace ytmcpp {
namespace {

// One global curl init for the process; cheap after the first call.
std::once_flag g_curl_init;

struct CurlGlobal {
    CurlGlobal() { ::curl_global_init(CURL_GLOBAL_DEFAULT); }
    ~CurlGlobal() { ::curl_global_cleanup(); }
};

size_t write_body(char* ptr, size_t size, size_t nmemb, void* userdata) {
    static_cast<std::string*>(userdata)->append(ptr, size * nmemb);
    return size * nmemb;
}

size_t write_header(char* ptr, size_t size, size_t nmemb, void* userdata) {
    const std::string line(ptr, size * nmemb);
    auto is_set_cookie = [](const std::string& s) {
        if (s.size() < 11) return false;
        std::string prefix = s.substr(0, 11);
        for (auto& c : prefix) c = static_cast<char>(std::tolower(c));
        return prefix == "set-cookie:";
    };
    if (is_set_cookie(line)) {
        std::string value = line.substr(11);
        // Trim trailing CRLF / whitespace.
        while (!value.empty() && (value.back() == '\r' || value.back() == '\n' ||
                                  value.back() == ' ' || value.back() == '\t')) {
            value.pop_back();
        }
        static_cast<std::vector<std::string>*>(userdata)
            ->push_back(value);
    }
    return size * nmemb;
}

}  // namespace

HttpClient::HttpClient() {
    std::call_once(g_curl_init, [] {
        static CurlGlobal global;  // Cleaned up at process exit.
    });
    user_agent_ =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36";
}

HttpClient::~HttpClient() = default;

HttpResponse HttpClient::get(const std::string& url,
                             const std::vector<std::string>& headers) {
    return perform(url, headers, nullptr);
}

HttpResponse HttpClient::post_json(const std::string& url, const std::string& body,
                                   const std::vector<std::string>& headers) {
    return perform(url, headers, &body);
}

HttpResponse HttpClient::perform(const std::string& url,
                                  const std::vector<std::string>& headers,
                                  const std::string* post_body) {
    HttpResponse out;
    CURL* curl = ::curl_easy_init();
    if (!curl) return out;

    struct curl_slist* header_list = nullptr;
    for (const auto& h : headers) header_list = ::curl_slist_append(header_list, h.c_str());
    if (post_body) {
        header_list = ::curl_slist_append(header_list, "Content-Type: application/json");
    }

    ::curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    ::curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    ::curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent_.c_str());
    ::curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    ::curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body);
    ::curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out.body);
    ::curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, write_header);
    ::curl_easy_setopt(curl, CURLOPT_HEADERDATA, &out.set_cookies);
    ::curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(timeout_s_));
    ::curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");  // Built-in gzip/deflate.
    if (!proxy_.empty()) {
        ::curl_easy_setopt(curl, CURLOPT_PROXY, proxy_.c_str());
    }
    if (post_body) {
        ::curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body->c_str());
        ::curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                           static_cast<long>(post_body->size()));
    }

    const CURLcode rc = ::curl_easy_perform(curl);
    if (rc == CURLE_OK) {
        ::curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.status);
    } else {
        out.status = 0;  // Transport failure (offline, timeout, ...).
    }

    ::curl_slist_free_all(header_list);
    ::curl_easy_cleanup(curl);
    return out;
}

std::string HttpClient::url_encode(const std::string& s) {
    std::string out;
    const char* hex = "0123456789ABCDEF";
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

}  // namespace ytmcpp
