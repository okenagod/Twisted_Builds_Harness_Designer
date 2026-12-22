// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LibraryStore.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace tbh::app {

class PremadeIncludesEditor;

// #13: Save Selection as Assembly: a name (required) and a description, saved into the
// library named `libraryName` (the one under Preferences > Save my edits to).
// #16: with `premade` (the selection), Save Selection as Pre-made Part: also the part number
// (required), the kind (guessed) and which of its wired free ends come crimped, and with
// which contact.
class SaveAssemblyDialog : public QDialog
{
    Q_OBJECT

public:
    SaveAssemblyDialog(const QString &libraryName, QWidget *parent = nullptr, const Harness *premade = nullptr);

    QString name() const;
    QString description() const;
    QString partNumber() const;                      // "" unless pre-made
    PremadeKind kind() const;                        // None unless pre-made
    PremadeIncludes includes() const;                // the Included parts checklist
    QHash<QString, QString> crimpedFreeEnds() const; // free end id -> contact part number

private:
    QLineEdit *m_name;
    QPlainTextEdit *m_description;
    QLineEdit *m_partNumber = nullptr;
    QComboBox *m_kind = nullptr;
    PremadeIncludesEditor *m_includes = nullptr;
    QTableWidget *m_freeEnds = nullptr;
};

// #13: Insert Assembly: the assemblies of every library, and Insert from File... for any
// .tbh file. After accept(), path() is the file to insert.
class InsertAssemblyDialog : public QDialog
{
    Q_OBJECT

public:
    InsertAssemblyDialog(std::vector<libraryStore::AssemblyFile> assemblies, QWidget *parent = nullptr);

    QString path() const { return m_path; }
    // Picks the assembly on `row` (what double-click and Insert do).
    void chooseRow(int row);
    // Chooses a file instead (what Insert from File... does after its file dialog).
    void chooseFile(const QString &path);

private:
    std::vector<libraryStore::AssemblyFile> m_assemblies;
    QTableWidget *m_table;
    QPushButton *m_insert;
    QString m_path;
};

} // namespace tbh::app
