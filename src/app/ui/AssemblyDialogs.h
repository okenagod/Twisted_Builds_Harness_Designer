// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LibraryStore.h"

#include <QDialog>

class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace tbh::app {

// #13: Save Selection as Assembly: a name (required) and a description, saved into the
// library named `libraryName` (the one under Preferences > Save my edits to).
class SaveAssemblyDialog : public QDialog
{
    Q_OBJECT

public:
    SaveAssemblyDialog(const QString &libraryName, QWidget *parent = nullptr);

    QString name() const;
    QString description() const;

private:
    QLineEdit *m_name;
    QPlainTextEdit *m_description;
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
