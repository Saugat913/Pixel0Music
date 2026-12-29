#include "taste.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cctype>
#include <unordered_set>

namespace aeri {
int ListeningClock::advance(float elapsed, float duration, bool audible) {
    if (!audible || elapsed <= 0 || elapsed > 2 || duration <= 0) return 0;
    seconds += elapsed;
    const int next = seconds >= duration * .9f ? 5 : seconds >= duration * .5f ? 3 :
                     seconds >= 10 ? 1 : 0;
    if (next <= stage) return 0;
    stage = next;
    return next;
}

void Taste::load(const std::string& file) {
    Taste fresh;
    fresh.path = file;
    std::ifstream stream(file);
    if (stream) {
        try {
            const auto j = nlohmann::json::parse(stream);
            j.at("languages").get_to(fresh.languages);
            if (j.contains("genres")) j.at("genres").get_to(fresh.genres);
            if (j.contains("preferred_artists")) j.at("preferred_artists").get_to(fresh.preferred_artists);
            j.at("hidden").get_to(fresh.hidden);
            j.at("blocked").get_to(fresh.blocked);
            j.at("more").get_to(fresh.more);
            fresh.discovery = std::clamp(j.at("discovery").get<int>(), 0, 2);
            fresh.learn = j.at("learn").get<bool>();
            for (const auto& e : j.at("events")) {
                if (fresh.events.size() == 300) break;
                Track t{.id=e.at("id"), .title=e.at("title"), .artist=e.at("artist"), .album=e.value("album",""),
                        .artwork_url=e.at("art"), .duration_sec=e.at("duration")};
                fresh.events.push_back({t, e.at("points"), e.at("time")});
            }
        } catch (const nlohmann::json::exception&) {
            fresh = Taste{};
            fresh.path = file;
        }
    }
    *this = std::move(fresh);
}

bool Taste::save() const {
    if (path.empty()) return false;
    try {
        nlohmann::json j = {{"languages",languages},{"genres",genres},
            {"preferred_artists",preferred_artists},{"hidden",hidden},{"blocked",blocked},
            {"more",more},{"discovery",discovery},{"learn",learn},{"events",nlohmann::json::array()}};
        for (const auto& [t,points,time] : events)
            j["events"].push_back({{"id",t.id},{"title",t.title},{"artist",t.artist},
                {"album",t.album},{"art",t.artwork_url},{"duration",t.duration_sec},{"points",points},{"time",time}});
        std::ofstream out(path+".tmp");
        out << j.dump();
        out.close();
        if (!out) return false;
        std::error_code ec;
        std::filesystem::rename(path+".tmp",path,ec);
        return !ec;
    } catch (const nlohmann::json::exception&) { return false; }
}

bool Taste::allows(const Track& t) const {
    return !t.id.empty() && !hidden.contains(t.id) && !blocked.contains(t.artist);
}

void Taste::record(const Track& t, int points, int64_t now) {
    if (!learn || t.id.empty()) return;
    if (events.size() >= 300) events.erase(events.begin());
    events.push_back({t,points,now});
}

std::string preference_key(std::string text) {
    for (auto& c : text) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
    return text;
}

static std::vector<std::string> lines(std::initializer_list<const char*> chunks) {
    std::vector<std::string> result;
    for (auto data : chunks) {
        std::istringstream input(data);
        for (std::string line; std::getline(input,line);) result.push_back(line);
    }
    return result;
}

const std::vector<std::string>& preference_names(bool genres) {
    static const auto languages = lines({
#include "languages.inc"
    });
    static const auto styles = lines({
#include "genres.inc"
    });
    return genres ? styles : languages;
}

// Only infer languages from common explicit labels. Many short language
// names are ordinary words in song titles. Uncommon selections still seed search.
static std::set<std::string> tags(const Track& t, const std::set<std::string>& selected) {
    static const auto known = [] {
        std::unordered_set<std::string> names{"nepali","hindi","english","korean","japanese",
            "punjabi","spanish","french","portuguese","bengali","tamil","urdu","arabic","mandarin"};
        for (const auto& style : preference_names(true)) names.insert(preference_key(style));
        return names;
    }();
    auto label = preference_key(t.title + " / " + t.album);
    for (char& c : label)
        if (static_cast<unsigned char>(c)<128 && !std::isalnum(static_cast<unsigned char>(c))
            && c!='-' && c!='&') c=' ';
    std::istringstream words(label);
    std::set<std::string> result;
    std::string prev, pair;
    for (std::string word; words >> word;) {
        if (word=="hip-hop" || word=="hiphop") result.insert("hip hop");
        if (word=="kpop") result.insert("k-pop");
        if (word=="lofi") result.insert("lo-fi");
        for (const auto& key : {word, prev+" "+word, pair+" "+word})
            if (known.contains(key) || selected.contains(key)) result.insert(key);
        pair = prev+" "+word;
        prev = word;
    }
    return result;
}

std::vector<Track> Taste::rank(const std::vector<Track>& pool, const std::vector<Track>& likes,
    const std::vector<FollowedArtist>& follows, const std::vector<UserPlaylist>& lists,
    int64_t now, const Track* seed) const {
    std::map<std::string,double> artist, song, affinity;
    std::set<std::string> recent, familiar;
    auto observe = [&](const Track& t, double weight) {
        if (!allows(t)) return;
        artist[t.artist] += weight;
        for (const auto& tag : tags(t,languages)) affinity[tag] += weight;
    };
    for (const auto& f : follows) artist[f.name] += 7;
    for (const auto& t : likes) { song[t.id] += 5; observe(t,3); }
    std::set<std::string> saved;
    for (const auto& list : lists)
        for (const auto& t : list.tracks)
            if (saved.insert(t.id).second) { song[t.id] += 2; observe(t,1); }
    for (const auto& [t,points,when] : events) {
        const double age = std::max(0., double(now)-double(when));
        // A skip is weak artist evidence, stronger evidence about this song.
        // Session intent fades in minutes, durable taste in weeks.
        const double weight = points * std::exp2(-age / (21*86400));
        observe(t, weight * (points < 0 ? .25 : .6 + std::exp2(-age/1800)));
        song[t.id] += weight * (points < 0 ? 3 : .5);
        if (age < 21600) recent.insert(t.id);
    }
    for (const auto& [id,name] : preferred_artists)
        if (more.contains(id)) artist[name] += 12;
    for (const auto& t : pool)
        if (more.contains(t.id) && !preferred_artists.contains(t.id) && familiar.insert(t.id).second)
            artist[t.artist] += 12;
    artist[""] = 0;
    const auto seed_tags = seed ? tags(*seed,languages) : std::set<std::string>{};
    struct Choice { const Track* track; double score; };
    std::vector<Choice> choices;
    std::set<std::string> seen;
    for (const auto& t : pool) {
        if (!allows(t) || !seen.insert(t.id).second || (seed && seed->id == t.id)) continue;
        double score = std::clamp(artist[t.artist],-10.,12.) + std::clamp(song[t.id],-30.,7.);
        double related = 0;
        bool preferred_language = false, preferred_style = false;
        for (const auto& tag : tags(t,languages)) {
            preferred_language |= languages.contains(tag);
            preferred_style |= genres.contains(tag);
            related += 4 * std::tanh(affinity[tag]/5) + (seed_tags.contains(tag) ? 3 : 0);
        }
        score += 10*preferred_language + 8*preferred_style + std::clamp(related,-5.,6.);
        // In Explore, reward related discoveries over replaying an exact match.
        if (discovery == 2 && song[t.id] > 0) score -= std::min(song[t.id],7.);
        if (recent.contains(t.id)) score -= 22;
        if (artist[t.artist] == 0 && song[t.id] == 0) score += (discovery-1)*10;
        if (seed && !seed->artist.empty() && seed->artist == t.artist) score += 4;
        choices.push_back({&t,score});
    }
    // Preserve retrieval order on ties. Penalize repeats as each slot is filled.
    std::vector<Track> result;
    std::map<std::string,int> counts;
    while (!choices.empty() && result.size()<32) {
        auto score = [&](const Choice& c) {
            const auto& a = c.track->artist;
            return c.score - (a.empty() ? 0 : 6*counts[a] +
                (!result.empty() && result.back().artist == a ? 18 : 0));
        };
        auto best = std::max_element(choices.begin(),choices.end(),
            [&](const auto& a,const auto& b){return score(a)<score(b);});
        result.push_back(*best->track);
        ++counts[result.back().artist];
        choices.erase(best);
    }
    return result;
}
}
