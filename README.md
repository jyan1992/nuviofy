<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/img/nuviofy-logo-dark.png">
    <img src="docs/img/nuviofy-logo-light.png" width="440" alt="Nuviofy">
  </picture>
</h1>

<p align="center">
  <b>A fast, good-looking media app for Android TV, made for the remote and for the TV box you already own.</b><br>
  Bring your own sources. Nuviofy gives them artwork, trailers, a TV guide and a place to pick up where you left off.
</p>

<p align="center">
  <a href="https://github.com/jyan1992/nuviofy/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/jyan1992/nuviofy?label=release"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-blue"></a>
  <img alt="Android TV 7.0+" src="https://img.shields.io/badge/Android%20TV-7.0%2B-3ddc84">
  <img alt="Written in C with a little Kotlin" src="https://img.shields.io/badge/written%20in-C%20%2B%20a%20little%20Kotlin-555555">
</p>

<p align="center">
  <b>Install it from the TV:</b> open the <a href="https://www.aftvnews.com/downloader/">Downloader</a> app and enter the code<br>
</p>
<h2 align="center"><code>8405413</code></h2>
<p align="center">It always downloads the latest version.</p>

<p align="center"><img src="docs/img/cards-open.gif" width="720" alt="Moving along a row: the focused poster opens into a wide card with the title's logo"></p>

<p align="center">
  <a href="#why-try-it">Why try it</a> ·
  <a href="#whats-inside">What's inside</a> ·
  <a href="#install">Install</a> ·
  <a href="#first-start">First start</a> ·
  <a href="#found-a-bug">Found a bug?</a> ·
  <a href="#building">Building</a>
</p>

> [!NOTE]
> **Version 2.1.5 redesigns the interface screen by screen**: a new hero carousel, new cards, a rethought title page, ratings, parental guide and pause screen. See [what changed](https://github.com/jyan1992/nuviofy/releases/latest). Nuviofy is tested mainly on a Xiaomi Mi Box with Android 14; if something looks wrong on your device, please [tell me](#found-a-bug).

> [!IMPORTANT]
> Nuviofy **does not contain, host or distribute any movie, series or channel**. It only plays what your own add-ons, playlists and accounts provide, and you are responsible for the sources you add.

## Why try it

- **It stays smooth on modest hardware.** Nuviofy is written in C, with a small part in Kotlin for Android and video playback. It draws its own interface on the graphics chip, so an inexpensive TV box can aim for 60 frames per second even with a trailer playing behind the home.
- **It is calm to look at.** Windows and labels keep their size and their place while you move. Glass panels, soft glows and short animations are there to show where you are, and they can be reduced or turned off.
- **Films, series and live TV feel like one app.** Same remote keys, same player bar, same look.
- **You can see a setting before you choose it.** Every option has a small moving preview.

It is one take on what a TV app can be. If you like cinematic home screens and have a box that struggles with heavier apps, it may be a good fit.

## What's inside

**Home.** At the top, a carousel of large cards with the title's logo, its story and a muted trailer; you can pick between three styles. Below, a Top 10 row with big numbers that shows which titles are climbing, and posters that open into a wide card when you reach them. *Continue watching* has its own styles and shows each title's logo over the picture.

![The home: the hero carousel and the Top 10 row](docs/img/home.jpg)

Streaming platforms get their own cards, with a wall of their titles behind the logo, and upcoming films show their release date on the poster.

![Platforms in the hero carousel and in their own row](docs/img/platforms.jpg)

![Upcoming films with their release date on the poster](docs/img/upcoming.jpg)

**Discover.** Can't decide? You get one suggestion at a time, with the reason for it. Save it, skip it, or say you have already seen it: every answer shapes the next ones.

<img src="docs/img/discover.gif" width="720" alt="Discover: a title saved with the pink heart flies off to the right and the next card comes up from underneath">

**Title pages and trailers.** Trailers in your language when one exists, with the black bars cropped so that the picture fills the screen. One row of round buttons for your list, your rating and more, and a parental guide with clear icons (violence, language, fear and so on) right under the ratings. Cast, seasons and episodes are on the same page.

![A title page with the buttons, the ratings and the parental guide](docs/img/title.jpg)

**Ratings.** IMDb, Rotten Tomatoes, Trakt, TMDB and the other sources a title has, brought together in one score out of 100; press OK on it for one row per source. Your own rating is a thumbs button (*Didn't like it*, *Liked it*, *Loved it!*) or stars, and it goes to Trakt or Simkl.

![The ratings panel with each source](docs/img/ratings.jpg)

**Player.** One glass bar for everything, preview pictures while you seek, and a small window to keep watching while you browse. Opening the page of something you already started gets its last link ready, so it resumes sooner. While a stream loads you get *Plasma*, a set of soft moving rings.

<img src="docs/img/plasma.gif" width="720" alt="The Plasma rings turning while the video loads">

**Live TV.** M3U and Xtream playlists (several at once, each with its own connection limit), a guide with a live preview and quick channel zapping. On channels with a recording you can pause, go back and return to live.

![The TV guide: channels, programmes and how far each one is](docs/img/guide.jpg)

**Settings, rewritten.** Five groups, each split into a few clear topics, with search and previews. You can add, edit and remove add-ons on the TV, and apply one card style to several rows at once.

<img src="docs/img/settings.gif" width="720" alt="Moving through the settings: every entry has its own moving preview on the right">

**And also:**

- a guided test that lines up sound and picture for your TV, once;
- watch history on the TV, synced with your Nuvio account, Trakt, Simkl or a self-hosted Floppy diary;
- sources sorted by your audio and subtitle language, so auto play picks the right one;
- profiles, subtitles and about thirty interface languages;
- updates from inside the app, with notes in your language.

The pictures show the Italian interface; the app follows your language.

## Install

You need an Android TV or Google TV device with Android 7.0 or newer.

**From the TV.** Open the **Downloader** app, enter the code `8405413` and allow installs from that app when Android asks. The code always gives you the latest `armv7` version, which is the tested one and is right for most TV boxes and sticks.

**By hand.** Download the APK from the [latest release](https://github.com/jyan1992/nuviofy/releases/latest) and open it on the TV with a file manager, or use `adb install` from a computer:
- `armv7` for most TV boxes and sticks;
- `arm64` for devices with a 64-bit system. It is built the same way but has not been tested on a device yet.

**Updates.** Nuviofy looks for new versions in this repository's Releases and tells you when there is one. Nothing is installed until you confirm.

## First start

Nothing is bundled, so the home stays almost empty until you add something of yours.

1. **Sign in with a Nuvio account.** Scan the code on the screen with your phone, or type your e-mail and password. Your add-ons and progress come along. For now an account is required.
2. **Add your sources** in Settings: Stremio-compatible add-ons, or an M3U / Xtream playlist for live TV.
3. **Add a free TMDB key** (recommended). Cast photos, logos, trailers and suggestions come from TMDB, and each person uses their own key. Create one at [themoviedb.org](https://www.themoviedb.org/settings/api), copy the *API Key* (not the *Read Access Token*), then search for "TMDB" in Settings and type it in. It stays on the TV.

## Found a bug?

Please report it, even if it seems small. The quickest way is in the app: **Settings > About and help > Report a problem** shows a QR code. Scan it with your phone and the log downloads straight to it, ready to attach: version, device, Android version and only the useful lines, with no keys and with addresses cut at the host.

Then post it:

- here on GitHub, in [Issues](https://github.com/jyan1992/nuviofy/issues);
- or on Reddit, in a reply to the Nuviofy post.

It helps to know your device, its Android version, the Nuviofy version, and what you were doing. A photo of the screen is often enough. Before you post one, check that it doesn't show add-on addresses or passwords.

Ideas are welcome too.

## Privacy

Nuviofy has no server of its own, no analytics and no crash reporting. It talks to the services it needs for what you turn on, and each of them sees your IP address and the request:

- **Metadata and artwork:** TMDB, the Nuvio catalogue, Metahub, Kitsu, Wikiquote / Wikidata, and Fanart.tv, MDBList, RatingPosterDB or Seekr if you add a key.
- **Account and tracking:** Nuvio cloud, Trakt, Simkl, MDBList and WeTrakr if you link them, Floppy.
- **Playback:** your add-ons and playlists, YouTube for some trailers, TheIntroDB / IntroDB for intro markers.
- **Other:** GitHub to look for updates and a few missing files, Cloudflare or ipapi.co to find your country for streaming availability.

## Building

You need Linux with the Android SDK, the NDK (r27), CMake, Ninja and Gradle.

```sh
tools/android/deps.sh armeabi-v7a arm64-v8a                        # builds SDL2 and the other C libraries
NUVIO_APK_LITE=1 NUVIO_RUST_MKVCORE=0 tools/android.sh --debug-only   # APKs in build/android
```

This gives you a debug build, which installs next to the released app and does not update itself. For a release build, sign it with your own keystore: set `NUVIO_KEYSTORE`, `NUVIO_KEYSTORE_PASS`, `NUVIO_KEY_ALIAS` and `NUVIO_KEY_PASS`, then use `--release-only`.

Keys are read from a local properties file and are not in the repository. Without a key, the feature that needs it is not available: Trakt and Simkl sign-in, for example, need your own client ids. Never commit that file. The sources for other TV platforms are still here, but Nuviofy is built and tested only for Android.

## Credits

Nuviofy is a modified version of [Nuvio Legacy](https://github.com/VRF-Tech/nuvio-native-legacy) by iqui27 / VRF-Tech, a native rewrite of [Nuvio](https://github.com/NuvioMedia/NuvioTV) by NuvioMedia. Thank you to both. The changes in this repository date from December 2026, and the license stays [GPL-3.0](LICENSE).

Nuviofy is an independent project, not affiliated with or endorsed by them or by any streaming service. This product uses the TMDB API but is not endorsed or certified by TMDB. Nuviofy uses Trakt but is not endorsed or certified by Trakt. Fonts and libraries keep their own licenses.
