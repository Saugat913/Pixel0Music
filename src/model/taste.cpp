#include "taste.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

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
            j.at("hidden").get_to(fresh.hidden);
            j.at("blocked").get_to(fresh.blocked);
            j.at("more").get_to(fresh.more);
            fresh.discovery = std::clamp(j.at("discovery").get<int>(), 0, 2);
            fresh.learn = j.at("learn").get<bool>();
            for (const auto& e : j.at("events")) {
                if (fresh.events.size() == 300) break;
                Track t{.id=e.at("id"), .title=e.at("title"), .artist=e.at("artist"),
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
        nlohmann::json j = {{"languages",languages},{"hidden",hidden},{"blocked",blocked},
            {"more",more},{"discovery",discovery},{"learn",learn},{"events",nlohmann::json::array()}};
        for (const auto& [t,points,time] : events)
            j["events"].push_back({{"id",t.id},{"title",t.title},{"artist",t.artist},
                {"art",t.artwork_url},{"duration",t.duration_sec},{"points",points},{"time",time}});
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

// Metadata hints only. Do not equate a script, country or artist with a language.
static std::string language(const Track& t) {
    auto label = t.title + " " + t.album;
    for (auto& c : label) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
    for (auto name : {"nepali","hindi","english","korean","japanese","punjabi"})
        if ((" "+label+" ").find(std::string(" ")+name+" ") != std::string::npos) return name;
    return {};
}

std::vector<Track> Taste::rank(const std::vector<Track>& pool, const std::vector<Track>& likes,
    const std::vector<FollowedArtist>& follows, const std::vector<UserPlaylist>& lists,
    int64_t now, const Track* seed) const {
    std::map<std::string,double> artist, song, lang;
    for (const auto& f : follows) artist[f.name] += 7;
    for (const auto& t : likes) { song[t.id] += 5; artist[t.artist] += 3; }
    for (const auto& list : lists)
        for (const auto& t : list.tracks) { song[t.id] += 2; artist[t.artist] += 1; }
    for (const auto& [t,points,when] : events) {
        double age = std::max(0., double(now)-double(when));
        double weight = points * std::exp2(-age / (21*86400));
        artist[t.artist] += weight * (age < 1800 ? 1.6 : .65);
        song[t.id] += points < 0 ? weight * 3 : age < 21600 ? -12 : weight * .5;
        lang[language(t)] += weight;
    }
    for (const auto& t : pool) if (more.contains(t.id)) artist[t.artist] += 12;
    artist[""] = 0;
    struct Choice { const Track* track; double score; };
    std::vector<Choice> choices;
    std::set<std::string> seen;
    for (const auto& t : pool) {
        if (!allows(t) || !seen.insert(t.id).second || (seed && seed->id == t.id)) continue;
        auto key = language(t);
        double score = std::clamp(artist[t.artist],-10.,12.) + std::clamp(song[t.id],-30.,7.);
        if (!key.empty()) score += (languages.contains(key) ? 10 : 0) + std::clamp(lang[key],-3.,3.);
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
