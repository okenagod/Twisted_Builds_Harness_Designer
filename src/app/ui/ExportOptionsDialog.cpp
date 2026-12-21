// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ExportOptionsDialog.h"

#include "Preferences.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QSettings>
#include <QVBoxLayout>

namespace tbh::app {

namespace {

constexpr auto kPageSizeKey = "export/pdfPageSize";
constexpr auto kNotesKey = "export/notes";
constexpr auto kBomKey = "export/bom";
constexpr auto kFlagNotesKey = "export/flagNotes";

const QList<QPageSize::PageSizeId> &pageSizes()
{
    static const QList<QPageSize::PageSizeId> sizes = {QPageSize::Letter, QPageSize::Tabloid, QPageSize::A4,
                                                       QPageSize::A3};
    return sizes;
}

} // namespace

ExportOptionsDialog::ExportOptionsDialog(const QString &title, std::optional<QPageSize::PageSizeId> pageSize,
                                         bool sections, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    auto *layout = new QVBoxLayout(this);
    if (pageSize) {
        m_pageSize = new QComboBox(this);
        const QStringList names = {tr("Letter (8.5 \u00d7 11 in)"), tr("Tabloid (11 \u00d7 17 in)"), tr("A4"), tr("A3")};
        for (qsizetype i = 0; i < pageSizes().size(); ++i)
            m_pageSize->addItem(names[i], int(pageSizes()[i]));
        m_pageSize->setCurrentIndex(std::max(0, m_pageSize->findData(int(*pageSize))));
        m_pageSize->setAccessibleName(tr("Page size"));
        auto *form = new QFormLayout;
        form->addRow(tr("&Page size (printed in landscape):"), m_pageSize);
        layout->addLayout(form);
    }
    if (sections) {
        PdfExportOptions saved;
        applySaved(saved);
        auto *box = new QGroupBox(tr("Include"), this);
        auto *boxLayout = new QVBoxLayout(box);
        m_notes = new QCheckBox(tr("&Description (title block row and the layout sheet's Notes box)"), box);
        m_notes->setToolTip(tr("Print the harness description from the Harness panel"));
        m_notes->setChecked(saved.description);
        boxLayout->addWidget(m_notes);
        m_flagNotes = new QCheckBox(tr("&Flag notes (numbered symbols on the layout, their text in the Notes box)"), box);
        m_flagNotes->setChecked(saved.flagNotes);
        boxLayout->addWidget(m_flagNotes);
        m_bom = new QCheckBox(tr("&Bill of materials (parts, wire, cables, sleeving, other items)"), box);
        m_bom->setChecked(saved.bom);
        boxLayout->addWidget(m_bom);
        layout->addWidget(box);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

QPageSize::PageSizeId ExportOptionsDialog::pageSize() const
{
    return m_pageSize ? QPageSize::PageSizeId(m_pageSize->currentData().toInt()) : QPageSize::Letter;
}

void ExportOptionsDialog::applyTo(PdfExportOptions &options) const
{
    if (m_notes)
        options.description = m_notes->isChecked();
    if (m_bom)
        options.bom = m_bom->isChecked();
    if (m_flagNotes)
        options.flagNotes = m_flagNotes->isChecked();
}

void ExportOptionsDialog::save() const
{
    QSettings settings;
    if (m_pageSize)
        settings.setValue(QLatin1StringView(kPageSizeKey), int(pageSize()));
    if (m_notes)
        settings.setValue(QLatin1StringView(kNotesKey), m_notes->isChecked());
    if (m_bom)
        settings.setValue(QLatin1StringView(kBomKey), m_bom->isChecked());
    if (m_flagNotes)
        settings.setValue(QLatin1StringView(kFlagNotesKey), m_flagNotes->isChecked());
}

void ExportOptionsDialog::accept()
{
    save();
    QDialog::accept();
}

void ExportOptionsDialog::applyTitleBlockPreferences(PdfExportOptions &options)
{
    const QString path = preferences::titleBlockLogoPath();
    options.logo = path.isEmpty() ? QImage() : QImage(path);
    options.companyText = preferences::titleBlockText();
}

void ExportOptionsDialog::applySaved(PdfExportOptions &options)
{
    const QSettings settings;
    // The key of 0.1.3's first "Notes box" check box: a choice made then carries over.
    options.description = settings.value(QLatin1StringView(kNotesKey), PdfExportOptions{}.description).toBool();
    options.bom = settings.value(QLatin1StringView(kBomKey), PdfExportOptions{}.bom).toBool();
    options.flagNotes = settings.value(QLatin1StringView(kFlagNotesKey), PdfExportOptions{}.flagNotes).toBool();
}

} // namespace tbh::app
