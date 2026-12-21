// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

// The user's parts library file (per user, outside any harness).
namespace tbh::app::libraryStore {

QString userLibraryPath();
// The approximate seed library shipped with the app.
Library defaultLibrary();
// The user's library; the seed library if there is none yet. If the file exists but cannot
// be read, returns the seed library and explains why in `warning` (the file is left alone).
// An existing library gets the seed entries added since it was last loaded
// (withNewSeedEntries()).
Library loadUserLibrary(QString *warning);
bool saveUserLibrary(const Library &library, QString *error);

// ---- Several libraries (#7) -----------------------------------------------------------
// Besides the personal library, folders that each hold a library.json (a shared drive, a git
// checkout), in order (QSettings "library/folders"). Paths as given; duplicates and empty
// entries are dropped.
QStringList libraryFolders();
void setLibraryFolders(const QStringList &folders);
// The library that edits are saved to: one of libraryFolders(), or "" for the personal library
// (the default, and the answer when the stored folder is no longer listed).
QString writableLibraryFolder();
void setWritableLibraryFolder(const QString &folder);
// The library file of `folder`: its library.json, or userLibraryPath() for "".
QString libraryFilePath(const QString &folder);

struct LoadedLibraries
{
    // Every library merged: the writable one first, then the personal one, then the folders
    // in order; the first with an id or part number wins (mergeLibraries()).
    Library merged;
    // The library edits are saved to (as read, for the Parts Library dialog).
    Library writable;
    QString writableFolder; // "" = personal
    // Each library as read, in merge order: (folder, "" = personal; library).
    std::vector<std::pair<QString, Library>> sources;
    // One line per library that is missing or could not be read (it is skipped).
    QStringList warnings;
};
// Reads the personal library (loadUserLibrary(), with its seed offers) and every folder's
// library.json. A writable folder whose library.json does not exist yet starts empty. Folders
// are only read here, never written.
LoadedLibraries loadLibraries();
// Saves `library` as the library of `folder` ("" = personal): pass
// LoadedLibraries::writableFolder, which falls back to the personal library when the chosen
// folder's file could not be read (so it is never overwritten).
bool saveWritableLibrary(const QString &folder, const Library &library, QString *error);

// "wireType:<id>", "sleeving:<id>", "connector:<part number>", "terminal:" / "seal:" /
// "plug:<part number>" for each entry of `library`.
QStringList seedEntryKeys(const Library &library);
// `library` plus the entries of `seed` it has never been offered (remembered in QSettings;
// before v0.1.2 by the version that added them), saved to the user library file. Entries
// the user deleted are not offered again; where the user has an entry with the same id or
// part number, theirs is kept.
Library withNewSeedEntries(const Library &library, const Library &seed);

} // namespace tbh::app::libraryStore
