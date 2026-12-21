// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QGroupBox>

class QComboBox;
class QListWidget;
class QPushButton;

namespace tbh::app {

// Preferences > Parts libraries (#7): the personal library (always first, not removable)
// and folders that each hold a library.json (a shared drive, a git checkout), in the order
// they are merged, plus which one gets the edits ("Save my edits to"). Folders only: the
// app reads files there and never fetches anything (REQUIREMENTS.md R1).
class LibraryFoldersBox : public QGroupBox
{
    Q_OBJECT

public:
    explicit LibraryFoldersBox(QWidget *parent = nullptr);

    // The folders in the list, in order (the personal library is not one of them).
    QStringList folders() const;
    // The library edits go to: one of folders(), or "" for the personal library.
    QString writableFolder() const;
    // Adds a folder at the end (Add Folder... asks for one); an empty or listed one is ignored.
    void addFolder(const QString &folder);
    // Writes the list and the writable choice to the settings (libraryStore). Returns true
    // when either changed, so the libraries need reading again.
    bool save() const;

private:
    void removeCurrent();
    void moveCurrent(int by);
    void rebuildWritableChoices(const QString &keep);
    void updateButtons();

    QListWidget *m_list;
    QComboBox *m_writable;
    QPushButton *m_remove;
    QPushButton *m_up;
    QPushButton *m_down;
};

} // namespace tbh::app
