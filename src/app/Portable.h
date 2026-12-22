// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <functional>

// "Run from the USB stick" mode (Phase 10, R1). Opt-in: a file `portable.ini` or a folder
// `portable-data/` beside the program keeps the settings, the personal parts library, its
// assemblies and the recovery files in `portable-data/`, so they travel with the stick.
namespace tbh::app::portable {

enum class Mode {
    Normal,           // nothing beside the program: the usual per-user locations
    Portable,         // data in `portable-data/` beside the program
    ReadOnlyFallback, // asked for, but `portable-data/` cannot be written: the usual locations
};

struct Setup {
    Mode mode = Mode::Normal;
    QString dataFolder; // the `portable-data/` folder (Portable and ReadOnlyFallback)
};

// Where `portable.ini` / `portable-data/` are looked for: on Linux the folder holding the
// .AppImage file when run as an AppImage (APPIMAGE), else the folder of the executable.
QString programFolder();
// The folder to look in for a program in `exeFolder`: `exeFolder` itself when portable.ini or
// portable-data/ is there; else, when `exeFolder` is named "bin" and its parent has one, the
// parent (the Windows zip: <root>/portable.ini beside <root>/bin/); else `exeFolder`.
// programFolder() uses it on Windows.
QString portableFolderFor(const QString &exeFolder);
// "Can the program write in this folder?" The real check writes and removes a probe file;
// tests pass a stand-in, because Windows ignores read-only permission bits on folders.
using WriteCheck = std::function<bool(const QString &folder)>;
bool canWriteIn(const QString &folder);
// Looks at `folder` (creates `portable-data/` when only `portable.ini` is there, and checks it
// can be written, with `canWrite` or else canWriteIn()). No other side effects.
Setup detect(const QString &folder, const WriteCheck &canWrite = {});
// Makes `setup` the one in use. Call in main() before anything reads QSettings. Portable:
// QSettings become an INI file in `<data>/settings/`; Normal puts back the usual settings.
void apply(const Setup &setup);
const Setup &current();

// The folder for the personal library, its assemblies and the recovery files.
QString dataLocation();
// The one warning shown for ReadOnlyFallback ("" otherwise).
QString fallbackWarning(const Setup &setup);
// For Help > About: which mode, and the data folder.
QString aboutText();

} // namespace tbh::app::portable
