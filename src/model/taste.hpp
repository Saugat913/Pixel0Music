#pragma once
#include "music_db.hpp"
#include <ctime>
#include <map>
#include <set>

namespace aeri {
struct ListeningClock {
    float seconds = 0;
    int stage = 0;
    int advance(float elapsed, float duration, bool audible);
    bool skipped() const { return stage == 0 && seconds >= 1 && seconds < 10; }
};

std::string preference_key(std::string text);
const std::vector<std::string>& preference_names(bool genres);

struct Taste {
    struct Event {
        Track track;
        int points;
        int64_t time;
    };
    std::vector<Event> events;
    std::set<std::string> languages, genres, hidden, blocked, more;
    std::map<std::string,std::string> preferred_artists;
    int discovery = 1;
    bool learn = true;
    std::string path;

    void load(const std::string& file);
    bool save() const;
    bool allows(const Track& track) const;
    void record(const Track& track, int points, int64_t now);
    std::vector<Track> rank(const std::vector<Track>& pool, const std::vector<Track>& likes,
        const std::vector<FollowedArtist>& follows, const std::vector<UserPlaylist>& lists,
        int64_t now, const Track* seed = nullptr) const;
};
}
