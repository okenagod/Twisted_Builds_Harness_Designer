// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

class QCoreApplication;

namespace tbh::app {

// Installs translators for `language` (a code from availableLanguages(), or "" for the
// system language): Qt's own strings (standard buttons and dialogs) when available, and the
// app's strings. English is the source language; its catalog only supplies plural forms
// ("1 wire" / "2 wires") and is used whenever no catalog exists for the language.
// A catalog in translationsFolder() goes before the built-in one of the same language, which
// fills in what it lacks.
void installTranslators(QCoreApplication &app, const QString &language = {});

// Codes ("cs", "en", "pt_BR") of the languages there is a catalog for: built in, or added to
// translationsFolder(). Sorted, English always among them.
QStringList availableLanguages();
// A language's name in that language ("čeština"), or the code when Qt does not know it.
QString languageName(const QString &code);

// Where translations the user added are kept (beside the personal parts library).
QString translationsFolder();
// Copies a compiled catalog (.qm, Qt Linguist > File > Release) to translationsFolder(), over
// an earlier one of the same language. Returns its language code, or "" and sets `error`.
QString addTranslationFile(const QString &path, QString *error);

} // namespace tbh::app
