# ytmcpp - a YouTube Music client library for C++17

A C++ port of the YouTube Music (InnerTube) API layer of
[ytm-rs / Aeri](https://github.com/grapedjuice/ytm-rs): the same endpoints, the
same request contexts and headers, the same response parsing, the same
resilience. Written for readers of the companion guide, "YouTube Music
InnerTube API - A C++ Implementation Guide".

YouTube Music has no public API for playback or library management; the web
player (and every third-party client) talks to Google's private **InnerTube**
API at `https://music.youtube.com/youtubei/v1/<endpoint>`. ytm-rs is one of the
most complete open implementations of it; this library carries its approach
over to idiomatic C++.

## Dependencies

- libcurl (HTTP)
- nlohmann/json (JSON; a single-header copy is vendored in `third_party/`)

```sh
mkdir build && cd build && cmake .. && make
./ytm_example "Home - Resonance"
```

## Layer map (one file per concern)

| File | Mirrors in ytm-rs | What it does |
| --- | --- | --- |
| `http.hpp/.cpp` | reqwest usage | GET / POST-JSON with headers, collects every `Set-Cookie` |
| `sha1.hpp/.cpp` | `sha1` crate | SAPISIDHASH authorization digest |
| `session.hpp/.cpp` | `webmusic.rs` `Session` | Cookie jar, SAPISIDHASH header, cookie rotation |
| `api.hpp/.cpp` | `ytmapi.rs` + `innertube.rs` | Client profiles, web bootstrap, context, `call()` with retries, `/player` |
| `parser.hpp/.cpp` | `ytm.rs` parsing | Renderer-tree walking: tracks, queues, shelves, streams |
| `ytmusic.hpp/.cpp` | `ytm.rs` endpoints | search, home, album, playlist, radio, lyrics, streams, likes, playlist edits |
| `models.hpp` | `model.rs` | Track / Card / Album / Stream |

## Quick start

```cpp
#include <ytmcpp/ytmusic.hpp>

ytmcpp::YtMusic ytm(".");              // "." = cache scraped web context here
auto page  = ytm.search_songs("Home - Resonance");
auto radio = ytm.radio(page.tracks[0].video_id, 25);
auto stream = ytm.audio_stream(page.tracks[0].video_id);   // visionOS /player
```

## Signing in

The session is a `Cookie` header from a signed-in youtube.com browser tab
(must contain `SAPISID`). Every request then also carries `Authorization:
SAPISIDHASH <time>_<sha1(time SAPISID origin)>`, exactly as the web client
sends it. Obtain the cookie from your browser's dev tools (Network tab ->
any youtube.com request -> request headers -> `Cookie`), or automate the
capture like ytm-rs does with an embedded webview that opens
`accounts.google.com` and lands on `music.youtube.com`.

```cpp
ytmcpp::Session session;
session.cookie = "SAPISID=...; SID=...; HSID=...; ...";
ytm.sign_in(session);
ytm.set_like(video_id, true);
auto id = ytm.create_playlist("My List", {video_id, other_id});
```

## What is deliberately NOT here (yet)

- `signatureCipher` / `n`-parameter solving for signed-in Premium streams
  (needs a JavaScript runtime for YouTube's player script; see the guide's
  streaming chapter for the visionOS path that avoids it entirely).
- HLS segment parsing (`hls_audio`), uploads, and the collaborative-playlist
  (`get_panel`) endpoints - straightforward extensions of `Api::call`.
- OAuth/TV device-code sign-in (ytm-rs itself uses cookie capture, not OAuth).

## Legal note

InnerTube is an internal Google API. This project is for interoperability and
personal use; it is not affiliated with Google, and YouTube may change or
restrict the endpoints at any time. Track yt-dlp's client definitions when
playback breaks - ytm-rs does the same.
