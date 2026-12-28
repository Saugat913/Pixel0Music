// ytmcpp example: search a song, open its album, build its radio, pick a
// stream URL, and read its lyrics. Anonymous throughout - no sign-in needed.
//
//   ./ytm_example "query"
//
// With YTMCPP_COOKIE set to a signed-in Cookie header (see README), it also
// likes the first result and creates a playlist.
#include <cstdlib>
#include <iostream>

#include <ytmcpp/ytmusic.hpp>

namespace {

std::string cookie_from_env() {
    const char* cookie = ::getenv("YTMCPP_COOKIE");
    return cookie ? cookie : "";
}

void print_track(const ytmcpp::Track& t, size_t i) {
    std::cout << "  " << (i + 1) << ". " << t.title;
    for (const auto& [name, id] : t.artists) std::cout << " - " << name;
    if (!t.album_title.empty()) std::cout << " (" << t.album_title << ")";
    std::cout << "  [" << t.video_id << "]\n";
}

}  // namespace

int main(int argc, char** argv) {
    const std::string query = argc > 1 ? argv[1] : "Resonance Home";
    try {
        ytmcpp::YtMusic ytm(/*cache_dir=*/".");

        // Sign in only if a cookie was given.
        const std::string cookie = cookie_from_env();
        if (!cookie.empty()) {
            ytmcpp::Session session;
            session.cookie = cookie;
            if (!session.has_auth_cookie()) {
                std::cerr << "YTMCPP_COOKIE has no SAPISID; not signing in\n";
            } else {
                ytm.sign_in(session);
                std::cout << "signed in\n";
            }
        }

        std::cout << "search: " << query << "\n";
        auto page = ytm.search_songs(query);
        if (page.tracks.empty()) {
            std::cerr << "no results\n";
            return 1;
        }
        for (size_t i = 0; i < page.tracks.size() && i < 5; ++i)
            print_track(page.tracks[i], i);

        const auto& song = page.tracks.front();

        std::cout << "\nradio:\n";
        auto radio = ytm.radio(song.video_id, 5);
        for (size_t i = 0; i < radio.size(); ++i) print_track(radio[i], i);

        std::cout << "\nstream (anonymous visionOS /player):\n";
        try {
            ytmcpp::Stream s = ytm.audio_stream(song.video_id);
            std::cout << "  itag " << s.itag << (s.opus ? " (Opus/WebM)" : " (AAC/MP4)")
                      << ", " << (s.size / 1024) << " KiB"
                      << ", " << (s.duration_ms / 1000) << " s\n  " << s.url << "\n";
        } catch (const std::exception& e) {
            // YouTube gates anonymous /player on some networks (datacenter IPs):
            // LOGIN_REQUIRED "Sign in to confirm you're not a bot". ytm-rs
            // treats this the same way - fall back to HLS, or require sign-in.
            std::cout << "  refused: " << e.what() << "\n";
        }

        std::cout << "\nlyrics (first lines):\n";
        std::string text = ytm.lyrics(song.video_id);
        for (size_t n = 0, lines = 0; n < text.size() && lines < 4; ++n)
            if (text[n] == '\n') ++lines;
        std::cout << (text.empty() ? "  (none)" : text.substr(0, 200)) << "\n";

        if (ytm.session()) {
            std::cout << "\nsigned-in extras:\n";
            if (ytm.set_like(song.video_id, true)) std::cout << "  liked\n";
            if (auto id = ytm.create_playlist("ytmcpp demo", {song.video_id}))
                std::cout << "  playlist " << *id << " created\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
