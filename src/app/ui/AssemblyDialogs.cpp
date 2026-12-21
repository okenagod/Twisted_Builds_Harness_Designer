// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/AssemblyDialogs.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace tbh::app {

SaveAssemblyDialog::SaveAssemblyDialog(const QString &libraryName, QWidget *parent)
    : QDialog(parent)
    , m_name(new QLineEdit(this))
    , m_description(new QPlainTextEdit(this))
{
    setWindowTitle(tr("Save as Assembly"));
    auto *intro = new QLabel(tr("Saves the selected connectors, splices and free ends, their pins and circuit text, "
                                "and the wires between them, to use again in other drawings (Place > Insert "
                                "Assembly...). It is saved in %1.")
                                 .arg(libraryName),
                             this);
    intro->setWordWrap(true);
    m_name->setPlaceholderText(tr("e.g. MotoHawk 112 ECU"));
    m_description->setPlaceholderText(tr("Optional, e.g. the three Molex plugs of the 112-pin module"));
    m_description->setTabChangesFocus(true);
    m_description->setFixedHeight(QFontMetrics(m_description->font()).lineSpacing() * 3 + 12);
    auto *form = new QFormLayout;
    form->addRow(tr("&Name:"), m_name);
    form->addRow(tr("&Description:"), m_description);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    QPushButton *save = buttons->button(QDialogButtonBox::Save);
    save->setEnabled(false);
    connect(m_name, &QLineEdit::textChanged, save, [save](const QString &text) { save->setEnabled(!text.trimmed().isEmpty()); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addLayout(form);
    layout->addWidget(buttons);
    resize(460, sizeHint().height());
}

QString SaveAssemblyDialog::name() const
{
    return m_name->text().trimmed();
}

QString SaveAssemblyDialog::description() const
{
    return m_description->toPlainText().trimmed();
}

namespace {

QString contentsText(const AssemblyContents &c)
{
    using D = InsertAssemblyDialog;
    QStringList parts;
    parts << (c.connectors == 1 ? D::tr("1 connector") : D::tr("%1 connectors").arg(c.connectors));
    parts << (c.pins == 1 ? D::tr("1 pin") : D::tr("%1 pins").arg(c.pins));
    if (c.splices > 0)
        parts << (c.splices == 1 ? D::tr("1 splice") : D::tr("%1 splices").arg(c.splices));
    if (c.wires > 0)
        parts << (c.wires == 1 ? D::tr("1 wire") : D::tr("%1 wires").arg(c.wires));
    return parts.join(QStringLiteral(", "));
}

} // namespace

InsertAssemblyDialog::InsertAssemblyDialog(std::vector<libraryStore::AssemblyFile> assemblies, QWidget *parent)
    : QDialog(parent)
    , m_assemblies(std::move(assemblies))
    , m_table(new QTableWidget(0, 4, this))
    , m_insert(new QPushButton(tr("&Insert"), this))
{
    setWindowTitle(tr("Insert Assembly"));
    auto *intro = new QLabel(tr("Inserted as a copy on this sheet: change it freely, the saved assembly stays as it is. "
                                "Save one with Edit > Save Selection as Assembly..."),
                             this);
    intro->setWordWrap(true);
    m_table->setHorizontalHeaderLabels({tr("Name"), tr("Description"), tr("Contents"), tr("Library")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setAccessibleName(tr("Assemblies"));
    for (const libraryStore::AssemblyFile &a : m_assemblies) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, 0, new QTableWidgetItem(a.name));
        m_table->setItem(row, 1, new QTableWidgetItem(a.description));
        m_table->setItem(row, 2, new QTableWidgetItem(contentsText(a.contents)));
        m_table->setItem(row, 3, new QTableWidgetItem(a.libraryFolder.isEmpty() ? tr("My library")
                                                                                : QDir::toNativeSeparators(a.libraryFolder)));
        m_table->item(row, 0)->setToolTip(QDir::toNativeSeparators(a.path));
    }
    m_table->resizeColumnsToContents();
    auto *empty = new QLabel(tr("No assemblies yet. Select connectors on the schematic and use Edit > Save Selection "
                                "as Assembly..., or insert any harness file with Insert from File..."),
                             this);
    empty->setWordWrap(true);
    empty->setVisible(m_assemblies.empty());

    m_insert->setDefault(true);
    m_insert->setEnabled(false);
    auto *fromFile = new QPushButton(tr("Insert from &File..."), this);
    fromFile->setToolTip(tr("Insert the connectors, splices, free ends and wires of any harness file"));
    auto *cancel = new QPushButton(tr("Cancel"), this);
    connect(m_table, &QTableWidget::itemSelectionChanged, m_insert,
            [this] { m_insert->setEnabled(!m_table->selectedItems().isEmpty()); });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row) { chooseRow(row); });
    connect(m_insert, &QPushButton::clicked, this, [this] { chooseRow(m_table->currentRow()); });
    connect(fromFile, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Insert from File"), QString(),
                                                          tr("Harness files (*.tbh)"));
        if (!path.isEmpty())
            chooseFile(path);
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(fromFile);
    buttons->addStretch();
    buttons->addWidget(m_insert);
    buttons->addWidget(cancel);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_table, 1);
    layout->addWidget(empty);
    layout->addLayout(buttons);
    resize(640, 360);
}

void InsertAssemblyDialog::chooseRow(int row)
{
    if (row < 0 || row >= int(m_assemblies.size()))
        return;
    chooseFile(m_assemblies[size_t(row)].path);
}

void InsertAssemblyDialog::chooseFile(const QString &path)
{
    m_path = path;
    accept();
}

} // namespace tbh::app
