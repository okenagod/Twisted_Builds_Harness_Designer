// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

class QCoreApplication;

namespace tbh::app {

// Makes every label, message box and tooltip show its text as typed. Qt's default
// (Qt::AutoText) renders any text that looks like HTML, so a name in a harness file from
// someone else, e.g. "<img src=...>", could make the program open a path that file chose (on
// Windows also one on another computer). Call once, before any widget is shown.
//
// A label that is meant to have markup says so with setTextFormat(Qt::RichText), and escapes
// (QString::toHtmlEscaped()) any name it puts in.
void installPlainText(QCoreApplication &app);

} // namespace tbh::app
