# Product requirements (standing rules for every version)

Status: v1, 2026-12-21. Requirements set by Dale (Twisted Builds LLC). Every plan, design note and code review is checked against this file.

## R1. Works fully offline (hard requirement)
Harness shops run the program on computers with **no internet access**, often copied over on a USB stick.

- **Every feature must work with no network connection.** That covers opening, editing, saving, the parts libraries, exports (PDF, CSV), printing, help, autosave and recovery.
- **The program never needs the internet to start or run.** There is no login or license check, no online activation, and no telemetry it relies on. It doesn't silently download fonts, libraries, help pages or updates.
- **Anything the program needs ships inside the package:** Qt plugins, fonts, the default parts library, translations, in-app help and image codecs. The release packages (Windows portable zip and installer, Linux AppImage, macOS dmg) must each be self-contained.
- **Allowed:** a link that opens the user's web browser, for example "Download the latest version" or "Report an issue". It has to be optional, and nothing can break when the link can't load.
- **Online add-ons are allowed only if they're optional and off by default.** The DigiKey/Mouser part import idea from #7 is an example. With no network, the program shows a plain message and every other feature keeps working. Never block or hang waiting on a network call.
- **Install by copying:** the Windows portable zip, the Linux AppImage and the macOS app must run after being copied from a USB stick, with no installer download and no extra runtime to fetch.
- **Review check:** new code must not add `Qt6::Network`, `QNetworkAccessManager` or any HTTP client unless it's behind an optional, off-by-default feature. The PM greps for these on every review.

Current state, checked 2026-12-21:
- The app has no network code: no `QNetwork*` and no URLs in `src/`.
- The only internet use is at build time: CMake downloads miniz during the build (`CMakeLists.txt`). Users never need that.
- Building on an offline machine would need a vendored copy. That's only relevant if a shop builds from source.

Open question for Dale:
- The portable zip keeps preferences, the personal library and autosave files in the user's app-data folder on each computer, not on the USB stick.
- Should there be a true "run from the stick" mode, where settings and the library live beside the program on the USB drive?

## R2. No built-in company identity (hard requirement)
The program is open source and used by many businesses. Nothing it prints or saves may name Twisted Builds, or any company, unless the user typed it in. Company name, logo, title-block text and copyright owner all come from Preferences or the harness file, and are empty by default. Copyright notices use the design's owner (the harness's *Copyright owner*, else the Preferences company name). With neither set, no © line is printed. (Credits in About/README for the project itself are fine.)
