<p align="center">
  <img src="logo.png" alt="Pixel0Music Logo" width="104" />
</p>

<h1 align="center">Pixel0Music</h1>

<p align="center">
  <strong>Official flagship tech demo for the <a href="https://github.com/sudarshan0sharma/Pixel0">Pixel0</a> C++23 cross-platform UI framework.</strong><br/>
  Built to prove rapid cross-platform development, ultra-low resource footprint, and native GPU + OS hardware integration across Android, iOS, Windows, macOS, and Linux from a single C++23 codebase.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Status-Experimental%20Tech%20Demo-orange?style=flat-square" alt="Experimental Tech Demo" />
  <a href="https://github.com/sudarshan0sharma/Pixel0"><img src="https://img.shields.io/badge/Built%20With-Pixel0%20C%2B%2B23-00599C?style=flat-square" alt="Pixel0 C++23" /></a>
  <img src="https://img.shields.io/badge/Footprint-%3C10%20MB%20Native-1ED760?style=flat-square" alt="Low Footprint" />
  <img src="https://img.shields.io/badge/License-MIT-blue?style=flat-square" alt="MIT License" />
</p>

> [!NOTE]
> **Experimental Tech Demo**: Pixel0Music is an early-development showcase built to stress-test the **[Pixel0](https://github.com/sudarshan0sharma/Pixel0)** framework in a real, feature-rich media application. Feedback, bug reports, and pull requests are welcome.

---

## Why This Demo Exists

- **One Codebase, Five Platforms**: The exact same C++23 UI and state code runs natively on Android (Vulkan), iOS (Metal), Windows (Vulkan + WASAPI), macOS (Metal), and Linux (Vulkan), adapting automatically between phone, tablet, and desktop layouts via `MediaQuery`.
- **Ultra-Low Resource Footprint**: Compiles to sub-10 MB stripped native APKs and a compact native desktop executable with 0% idle GPU usage, bounded 24 MiB LRU image caching, and zero VM or JS-bridge overhead.
- **Fast, Declarative C++23 UI**: Composable widgets (`ExpressiveApp`, `Provider`, `Scaffold`, `DraggableScrollableSheet`, `DraggableList`, `CachedNetworkImage`, `Slider`) with retained-mode layout, GPU mipmap cover-crop, and spring physics.
- **Deep Native OS & Hardware Integration**:
  - Real-time audio streaming, fast chunked local caching, and native OS playback controls (Android MediaSession, iOS AVPlayer + Lockscreen Now Playing, Windows Media Foundation + WASAPI).
  - Audio output selection on supported platforms. On macOS use the system output selector.
  - Synchronized line-by-line lyrics with smooth auto-scroll and tap-to-seek.
  - Relational **SQLite3** local library (`pixel0music.db`) for playlists, liked tracks, play history, queue persistence, and JSON backup/restore.
  - Custom macOS-style traffic-light desktop title bar (with hover symbols and native window drag) and native system tray right-click playback and navigation menu.

---

## Desktop Showcase (Windows / macOS / Linux)

<p align="center">
  <img src="screenshots/desktop_hero.jpg" alt="Desktop Hero View" width="100%" /><br/>
  <sub><b>Adaptive Desktop Layout &amp; Custom Chrome</b>: Custom traffic-light title bar, left navigation rail, responsive content grid, and modal Now Playing sheet.</sub>
</p>

<div align="center">
  <table>
    <tr>
      <td align="center" width="50%">
        <img src="screenshots/desktop_home.jpg" alt="Desktop Home Dashboard" width="100%" /><br/>
        <b>Responsive Home Dashboard</b><br/>
        <sub>Multi-column quick-access grid, GPU mipmap artwork, previously played history, and persistent miniplayer.</sub>
      </td>
      <td align="center" width="50%">
        <img src="screenshots/desktop_search.jpg" alt="Desktop Live Search" width="100%" /><br/>
        <b>Categorized Search &amp; Native Input</b><br/>
        <sub>Filter chips, top songs, circular artist cards, and playlists powered by native keyboard input.</sub>
      </td>
    </tr>
    <tr>
      <td align="center" width="50%">
        <img src="screenshots/desktop_player.jpg" alt="Desktop Now Playing" width="100%" /><br/>
        <b>Now Playing &amp; Wavy Seeker</b><br/>
        <sub>Artwork-derived ambient gradient, Material wavy progress bar, volume slider, and smooth modal sheet.</sub>
      </td>
      <td align="center" width="50%">
        <img src="screenshots/desktop_lyrics.jpg" alt="Desktop Synced Lyrics" width="100%" /><br/>
        <b>Synchronized Lyrics</b><br/>
        <sub>Timestamp-accurate active line highlight with smooth auto-centering and interactive seeking.</sub>
      </td>
    </tr>
    <tr>
      <td align="center" width="50%">
        <img src="screenshots/desktop_audio_output.jpg" alt="Audio Output Device Switcher" width="100%" /><br/>
        <b>Live Audio Output Switcher</b><br/>
        <sub>Available devices and routing controls depend on the platform.</sub>
      </td>
      <td align="center" width="50%">
        <img src="screenshots/desktop_playlist.jpg" alt="Desktop Playlist Sheet" width="100%" /><br/>
        <b>Expandable Playlist Sheet</b><br/>
        <sub>4-tile dynamic mosaic artwork, instant Play All, and one-tap Save to local SQLite library.</sub>
      </td>
    </tr>
  </table>
</div>

<p align="center">
  <img src="screenshots/desktop_tray.png" alt="Native System Tray Menu" width="300" /><br/>
  <sub><b>Native System Tray Integration</b>: Minimize to tray with right-click playback controls and quick route navigation.</sub>
</p>

---

## Mobile Showcase (Android Vulkan & iOS Metal)

<div align="center">
  <table>
    <tr>
      <td align="center" width="300">
        <img src="screenshots/android_home.jpg" alt="Mobile Home Dashboard" width="260" /><br/>
        <b>Home &amp; Retained Scroll</b><br/>
        <sub>Origin-only scroll translation, safe-area insets, Pull-to-Refresh physics, and floating miniplayer.</sub>
      </td>
      <td align="center" width="300">
        <img src="screenshots/android_search.jpg" alt="Mobile Live Search" width="260" /><br/>
        <b>Search &amp; Native IME</b><br/>
        <sub>Bidirectional cursor sync, categorized results, and persistent SQLite search history.</sub>
      </td>
    </tr>
    <tr>
      <td align="center" width="300">
        <img src="screenshots/android_player.jpg" alt="Mobile Now Playing" width="260" /><br/>
        <b>Now Playing Sheet</b><br/>
        <sub>Full-bleed artwork, ambient gradient backdrop, wavy seeker, volume slider, and output selector.</sub>
      </td>
      <td align="center" width="300">
        <img src="screenshots/android_lyrics.jpg" alt="Mobile Synced Lyrics" width="260" /><br/>
        <b>Synchronized Lyrics</b><br/>
        <sub>Fixed-height lyrics viewport that preserves bottom transport alignment when toggled.</sub>
      </td>
    </tr>
    <tr>
      <td align="center" width="300">
        <img src="screenshots/android_artist.jpg" alt="Mobile Artist Page" width="260" /><br/>
        <b>Artist Page &amp; Multi-Select</b><br/>
        <sub>Full-bleed hero banner, offline badge indicators, follow toggle, Save All, and batch track selection.</sub>
      </td>
      <td align="center" width="300">
        <img src="screenshots/android_playlist.jpg" alt="Mobile Playlist Sheet" width="260" /><br/>
        <b>Playlist Viewer Modal</b><br/>
        <sub>Draggable bottom sheet with 4-grid cover mosaic, Play All, and Save to Library.</sub>
      </td>
    </tr>
    <tr>
      <td align="center" width="300">
        <img src="screenshots/android_settings.jpg" alt="Mobile Settings Sheet" width="260" /><br/>
        <b>Settings &amp; Preferences</b><br/>
        <sub>Earlier settings preview. Options without playback support are hidden.</sub>
      </td>
      <td align="center" width="300">
        <img src="screenshots/android_notification.jpg" alt="Native OS Media Controls" width="260" /><br/>
        <b>Native OS MediaSession</b><br/>
        <sub>System notification shade and lockscreen playback controls with artwork and wavy progress sync.</sub>
      </td>
    </tr>
  </table>
</div>

---

## Building From Source

Pixel0Music links directly against the **[Pixel0](https://github.com/sudarshan0sharma/Pixel0)** SDK (`PIXELZERO_SDK_DIR`, or automatically via `../../` when cloned inside `Pixel0/examples/music`).

```bash
# Clone the Pixel0 framework and place Pixel0Music inside examples/music
git clone https://github.com/sudarshan0sharma/Pixel0.git
git clone https://github.com/sudarshan0sharma/Pixel0Music.git Pixel0/examples/music
cd Pixel0/examples/music
```

### Windows (Vulkan + WASAPI)

```bash
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

### Android (Split-per-ABI Release APKs)

```bash
pixelzero build --platform android --release --split-per-abi
```

### iOS & macOS (Metal)

```bash
# iOS Simulator
bash ../../scripts/build_ios_sim.sh

# macOS Desktop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

---

## Library and restore behavior

On macOS the library moves to `~/Library/Application Support/com.pixelzero.pixel0music`. The first launch copies the previous SQLite library when present and leaves the original intact. An existing destination takes precedence. Back up your library before testing upgrades.

JSON restore merges likes, artists and search history. Matching playlist IDs replace their previous contents. A nonempty queue replaces the current queue and pauses playback. Backups include personal listening data and search queries. Keep them private. Startup no longer imports arbitrary `cookie.json` files from the working directory.

### Local regression test

With the nested checkout above, run the following commands from the app directory. For sibling checkouts, add `-DPIXELZERO_SDK_DIR=../Pixel0` to the configure command.

```bash
cmake -S . -B build -DPIXEL0MUSIC_BUILD_TESTS=ON
cmake --build build --target test_music_library
ctest --test-dir build -R music_library --output-on-failure
```

## Contributing & Feedback

This project is an experimental showcase built on [Pixel0](https://github.com/sudarshan0sharma/Pixel0). Contributions and feedback are welcome:

- **Bug / Known Issue**: Open an Issue titled **`issue/<short-title>`** with platform and reproduction steps.
- **Feature Request**: Open an Issue titled **`feature/<short-title>`**.
- **Pull Requests**: Use **`fix/<short-title>`** or **`feature/<short-title>`** for branch names and PR titles.

---

## License

Released under the [MIT License](LICENSE).
