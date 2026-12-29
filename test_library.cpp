#include "src/model/music_db.hpp"

#include <sqlite3.h>

#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace aeri;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

int main() try {
    auto& db = MusicDb::instance();
    const auto dir = fs::temp_directory_path() / ("pixel0music-test-" + std::to_string(std::random_device{}()));
    CHECK(fs::create_directory(dir));
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            MusicDb::instance().close();
            std::error_code ignored;
            fs::remove_all(dir, ignored);
        }
    } cleanup{dir};
    const auto old = (dir / "old.db").string();
    const auto current = (dir / "current.db").string();
    const auto target = (dir / "target.db").string();

    CHECK(db.open(old));
    Track a{.id = "a", .title = "नेपाली गीत"}, b{.id = "b", .title = "Song B"};
    db.set_liked(a, true);
    db.record_search("नेपाल");
    CHECK(db.save_playlists({{"one", "Mix", {a, a, b}}, {"two", "Mix", {b}}}));
    CHECK(!db.save_playlists({{"one", "Bad", {a}}, {"one", "Bad", {b}}}));
    CHECK(db.load_playlists().size() == 2);
    CHECK(db.save_queue_and_state({a, b, a}, "a", 2, 0, true, 2));
    CHECK(db.update_position("a", 37.5f));
    CHECK(!db.update_position("b", 99.0f));
    db.close();

    CHECK(db.open(current, old));
    CHECK(fs::exists(old) && db.load_liked_tracks().at(0).title == a.title);
    const auto payload = db.export_user_backup_json();
    db.set_liked(a, false);
    db.close();
    CHECK(db.open(current, old));
    CHECK(db.load_liked_tracks().empty());
    db.close();
    CHECK(db.open(old));
    CHECK(db.load_liked_tracks().size() == 1);
    db.close();

    std::string result;
    bool replaced = true;
    CHECK(!db.import_user_backup_json(payload, result, &replaced) && !replaced);
    CHECK(db.open(target));
    CHECK(!db.import_user_backup_json("{}", result));
    CHECK(!db.import_user_backup_json(R"({"app":"Pixel0Music","schema_version":1,
        "user_liked":[{"id":"a"},{"id":"b","duration_sec":"unknown"}]})", result));
    CHECK(db.load_liked_tracks().empty());

    // Force a late SQL failure after the importer has written likes and playlists.
    sqlite3* other = nullptr;
    CHECK(sqlite3_open(target.c_str(), &other) == SQLITE_OK);
    CHECK(sqlite3_exec(other, "CREATE TRIGGER fail_restore BEFORE INSERT ON user_search_history "
                              "BEGIN SELECT RAISE(ABORT, 'test'); END;", nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(!db.import_user_backup_json(payload, result, &replaced) && !replaced);
    CHECK(db.load_liked_tracks().empty() && db.load_playlists().empty());
    CHECK(sqlite3_exec(other, "DROP TRIGGER fail_restore", nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(sqlite3_close(other) == SQLITE_OK);

    CHECK(db.import_user_backup_json(payload, result, &replaced) && replaced);
    CHECK(db.load_search_history().at(0) == "नेपाल");
    CHECK(db.load_playlists().at(0).tracks.size() == 2);
    CHECK(db.load_queue().size() == 3);
    const auto state = db.load_playback_state();
    CHECK(state.valid && state.queue_index == 2 && state.current_audio_id == "a");
    CHECK(state.position_sec == 37.5f && state.shuffle && state.repeat_mode == 2);
    CHECK(db.import_user_backup_json(R"({"app":"Pixel0Music","schema_version":1,"user_queue":[]})",
                                     result, &replaced) && !replaced);
    CHECK(db.load_queue().size() == 3);
    std::cout << "Library regression checks passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "Library check failed: " << error.what() << '\n';
    return 1;
}
