// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryFoldersBox.h"

#include "LibraryStore.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace tbh::app {

namespace {

constexpr int FolderRole = Qt::UserRole; // "" = the personal library

} // namespace

LibraryFoldersBox::LibraryFoldersBox(QWidget *parent)
    : QGroupBox(tr("Parts libraries"), parent)
    , m_list(new QListWidget(this))
    , m_writable(new QComboBox(this))
    , m_remove(new QPushButton(tr("Re&move"), this))
    , m_up(new QPushButton(tr("Mo&ve Up"), this))
    , m_down(new QPushButton(tr("Move Dow&n"), this))
{
    m_list->setAccessibleName(tr("Parts libraries"));
    m_list->setToolTip(tr("All of these are read and used together. When two have the same part, the one edits are "
                          "saved to wins, then your library, then the folders from the top."));
    auto *personal = new QListWidgetItem(tr("My library (on this computer)"), m_list);
    personal->setData(FolderRole, QString());
    personal->setToolTip(QDir::toNativeSeparators(libraryStore::userLibraryPath()));
    for (const QString &folder : libraryStore::libraryFolders())
        addFolder(folder);
    m_list->setCurrentRow(0);
    m_list->setFixedHeight(m_list->sizeHintForRow(0) * 5 + 2 * m_list->frameWidth());

    auto *add = new QPushButton(tr("A&dd Folder..."), this);
    add->setToolTip(tr("A folder holding a library.json: a shared or network drive, a USB stick, or a git checkout"));
    connect(add, &QPushButton::clicked, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Parts Library Folder"));
        if (!folder.isEmpty())
            addFolder(folder);
    });
    connect(m_remove, &QPushButton::clicked, this, &LibraryFoldersBox::removeCurrent);
    connect(m_up, &QPushButton::clicked, this, [this] { moveCurrent(-1); });
    connect(m_down, &QPushButton::clicked, this, [this] { moveCurrent(1); });
    connect(m_list, &QListWidget::currentRowChanged, this, &LibraryFoldersBox::updateButtons);

    auto *buttons = new QVBoxLayout;
    buttons->addWidget(add);
    buttons->addWidget(m_remove);
    buttons->addWidget(m_up);
    buttons->addWidget(m_down);
    buttons->addStretch();
    auto *row = new QHBoxLayout;
    row->addWidget(m_list, 1);
    row->addLayout(buttons);

    m_writable->setAccessibleName(tr("Save my edits to"));
    m_writable->setToolTip(tr("Edits in Edit > Parts Library are saved to this library only; the others are only read. "
                              "A folder without a library.json gets one on the first save."));
    rebuildWritableChoices(libraryStore::writableLibraryFolder());
    auto *writableLabel = new QLabel(tr("Save my &edits to:"), this);
    writableLabel->setBuddy(m_writable);
    auto *writableRow = new QHBoxLayout;
    writableRow->addWidget(writableLabel);
    writableRow->addWidget(m_writable, 1);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(row);
    layout->addLayout(writableRow);
    updateButtons();
}

QStringList LibraryFoldersBox::folders() const
{
    QStringList folders;
    for (int i = 1; i < m_list->count(); ++i)
        folders << m_list->item(i)->data(FolderRole).toString();
    return folders;
}

QString LibraryFoldersBox::writableFolder() const
{
    return m_writable->currentData().toString();
}

void LibraryFoldersBox::addFolder(const QString &folder)
{
    const QString clean = QDir::cleanPath(folder.trimmed());
    if (folder.trimmed().isEmpty() || folders().contains(clean))
        return;
    auto *item = new QListWidgetItem(QDir::toNativeSeparators(clean), m_list);
    item->setData(FolderRole, clean);
    item->setToolTip(QDir::toNativeSeparators(libraryStore::libraryFilePath(clean)));
    if (m_writable->count() > 0) // not while building the list
        rebuildWritableChoices(writableFolder());
    m_list->setCurrentItem(item);
}

void LibraryFoldersBox::removeCurrent()
{
    const int row = m_list->currentRow();
    if (row < 1) // the personal library stays
        return;
    delete m_list->takeItem(row);
    rebuildWritableChoices(writableFolder()); // a removed writable folder: back to personal
    updateButtons();
}

void LibraryFoldersBox::moveCurrent(int by)
{
    const int row = m_list->currentRow();
    const int to = row + by;
    if (row < 1 || to < 1 || to >= m_list->count()) // the personal library stays first
        return;
    QListWidgetItem *item = m_list->takeItem(row);
    m_list->insertItem(to, item);
    m_list->setCurrentRow(to);
    rebuildWritableChoices(writableFolder());
}

void LibraryFoldersBox::rebuildWritableChoices(const QString &keep)
{
    m_writable->clear();
    for (int i = 0; i < m_list->count(); ++i)
        m_writable->addItem(m_list->item(i)->text(), m_list->item(i)->data(FolderRole));
    m_writable->setCurrentIndex(std::max(0, m_writable->findData(keep)));
}

void LibraryFoldersBox::updateButtons()
{
    const int row = m_list->currentRow();
    m_remove->setEnabled(row >= 1);
    m_up->setEnabled(row >= 2);
    m_down->setEnabled(row >= 1 && row < m_list->count() - 1);
}

bool LibraryFoldersBox::save() const
{
    const bool changed =
        folders() != libraryStore::libraryFolders() || writableFolder() != libraryStore::writableLibraryFolder();
    libraryStore::setLibraryFolders(folders());
    libraryStore::setWritableLibraryFolder(writableFolder());
    return changed;
}

} // namespace tbh::app
