// ytmcpp - the high-level facade, mirroring ytm-rs's `ytm.rs` in miniature:
// search, home, albums, playlists, radio queues, streams, lyrics, and the
// library edits (likes, playlists).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ytmcpp/api.hpp"
#include "ytmcpp/http.hpp"
#include "ytmcpp/models.hpp"

namespace ytmcpp {

class YtMusic {
public:
    /// `cache_dir`: where the scraped client version / visitor ID persist.
    /// Empty string disables the disk cache.
    explicit YtMusic(const std::string& cache_dir = "");

    /// Sign in with cookies captured from a browser (the `Cookie:` header a
    /// signed-in youtube.com tab would send - must contain a SAPISID).
    /// See the guide's authentication chapter for how to obtain them.
    void sign_in(const Session& session);
    void sign_out();
    const std::optional<Session>& session() const;

    void set_locale(const std::string& hl, const std::string& gl);

    // ---------------------------------------------------------------- reading

    /// Search songs. Filtered searches land in the account's search history
    /// when signed in; pass auth=false for lookups that shouldn't (ytm-rs does).
    SearchPage search_songs(const std::string& query, bool auth = false);
    SearchPage search_continue(const std::string& token, bool auth = false);

    /// The home feed's shelves (Listen again, Quick picks, ...).
    std::vector<Card> home(bool auth = false);

    /// An album by browse id ("MPREb_...").
    Album album(const std::string& browse_id);
    Album album_continue(const Album& page);  ///< next page of `album()`'s answer

    /// A playlist by id, paged until the end (or `max_pages`).
    std::vector<Track> playlist(const std::string& playlist_id, int max_pages = 50,
                                bool auth = false);

    /// The queue /next builds for a song: itself, its radio, or a whole
    /// playlist when one was playing (`playlist_id` + `index`).
    std::vector<Track> watch_queue(const std::string& video_id,
                                   const std::optional<std::string>& playlist_id = {},
                                   bool auth = false);

    /// A song's radio (Auto Mix): RDAMVM + the video id, then follow the
    /// continuation until at least `limit` songs. ytm-rs's `radio()`.
    std::vector<Track> radio(const std::string& video_id, int limit = 25,
                             bool auth = false);

    /// The song's lyrics as plain text (the Lyrics tab, `MPLY...`),
    /// or "" when it has none.
    std::string lyrics(const std::string& video_id);

    // --------------------------------------------------------------- streams

    /// The audio stream of a song, via the anonymous visionOS /player
    /// (unciphered URLs; no PO token, no signature work). AAC only: pass
    /// aac_only=true (for .m4a downloads, or Made-for-Kids via ios_producer()).
    Stream audio_stream(const std::string& video_id, bool aac_only = false);

    // ----------------------------------------------------------- writing (auth)

    /// Like or un-like a song for the signed-in account.
    bool set_like(const std::string& video_id, bool like_it);
    bool dislike(const std::string& video_id);

    /// Create a private playlist; returns its id. Strips < and > from the
    /// title (YouTube Music rejects titles containing them).
    std::optional<std::string> create_playlist(const std::string& title,
                                               const std::vector<std::string>& video_ids = {});
    /// Add songs in one request. `skip_duplicates`: add only the ones it
    /// doesn't have; false asks, and fails (returns false) when any are there.
    bool add_to_playlist(const std::string& playlist_id,
                         const std::vector<std::string>& video_ids,
                         bool skip_duplicates = true);
    bool rename_playlist(const std::string& playlist_id, const std::string& title);
    bool remove_from_playlist(const std::string& playlist_id,
                              const std::vector<std::string>& video_ids);

private:
    nlohmann::json next(const std::string& video_id,
                        const std::optional<std::string>& playlist_id, bool auth,
                        const std::optional<std::string>& continuation = {});
    bool edit_playlist(const std::string& playlist_id,
                       const std::vector<nlohmann::json>& actions);

    HttpClient http_;
    Api api_;
};

}  // namespace ytmcpp
