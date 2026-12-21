// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ExportOptionsDialog.h"

#include "Preferences.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QSettings>
#include <QVBoxLayout>

namespace tbh::app {

namespace {

constexpr auto kPageSizeKey = "export/pdfPageSize";
constexpr auto kNotesKey = "export/notes";
constexpr auto kBomKey = "export/bom";
constexpr auto kFlagNotesKey = "export/flagNotes";
constexpr auto kLayoutKey = "export/layout";
constexpr auto kSchematicKey = "export/schematic";
constexpr auto kCutListKey = "export/cutList";
constexpr auto kPinoutsKey = "export/pinouts";
constexpr auto kHidePartNumbersKey = "export/hidePartNumbers";
constexpr auto kHideManufacturersKey = "export/hideManufacturers";
constexpr auto kHideLengthsKey = "export/hideLengths";
constexpr auto kNoticeKey = "export/notice";
constexpr auto kNoticeTextKey = "export/noticeText";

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
        // Phase 9 A: the sheets, e.g. the schematic alone for a customer.
        auto *sheetsBox = new QGroupBox(tr("Sheets"), this);
        auto *sheetsLayout = new QVBoxLayout(sheetsBox);
        auto addSheet = [&](const QString &text, bool checked, const QString &tip) {
            auto *box = new QCheckBox(text, sheetsBox);
            box->setChecked(checked);
            box->setToolTip(tip);
            sheetsLayout->addWidget(box);
            connect(box, &QCheckBox::toggled, this, &ExportOptionsDialog::updateOk);
            return box;
        };
        m_layout = addSheet(tr("&Layout (with the Notes box)"), saved.layout,
                            tr("The harness layout drawing with lengths"));
        m_schematic = addSheet(tr("&Schematic"), saved.schematic, tr("Every schematic sheet"));
        m_cutList = addSheet(tr("&Cut list (wires and cables)"), saved.cutList,
                             tr("The wire cut list and the cable list"));
        m_pinouts = addSheet(tr("P&inouts"), saved.pinouts, tr("A pin table for each connector"));
        m_bom = addSheet(tr("&Bill of materials (parts, wire, cables, sleeving, other items)"), saved.bom,
                         tr("BOM sheets after the pinouts, as on the BOM tab"));
        m_noSheets = new QLabel(tr("Choose at least one sheet."), sheetsBox);
        sheetsLayout->addWidget(m_noSheets);
        layout->addWidget(sheetsBox);

        auto *box = new QGroupBox(tr("On the sheets"), this);
        auto *boxLayout = new QVBoxLayout(box);
        m_notes = new QCheckBox(tr("&Description (title block row and the layout sheet's Notes box)"), box);
        m_notes->setToolTip(tr("Print the harness description from the Harness panel"));
        m_notes->setChecked(saved.description);
        boxLayout->addWidget(m_notes);
        m_flagNotes = new QCheckBox(tr("&Flag notes (numbered symbols on the layout, their text in the Notes box)"), box);
        m_flagNotes->setChecked(saved.flagNotes);
        boxLayout->addWidget(m_flagNotes);
        layout->addWidget(box);

        // Phase 9 D: copies for customers, without what it takes to build the harness.
        auto *share = new QGroupBox(tr("Share-safe copy"), this);
        auto *shareLayout = new QVBoxLayout(share);
        m_hidePartNumbers = new QCheckBox(tr("Hide part &numbers (connectors, terminals, seals, cables, BOM)"), share);
        m_hidePartNumbers->setChecked(saved.hidePartNumbers);
        m_hidePartNumbers->setToolTip(tr("The harness's own part number in the title block still prints"));
        shareLayout->addWidget(m_hidePartNumbers);
        m_hideManufacturers = new QCheckBox(tr("Hide &manufacturer names"), share);
        m_hideManufacturers->setChecked(saved.hideManufacturers);
        shareLayout->addWidget(m_hideManufacturers);
        m_hideLengths = new QCheckBox(tr("Hide &lengths (layout dimensions, cut lengths, BOM lengths)"), share);
        m_hideLengths->setChecked(saved.hideLengths);
        shareLayout->addWidget(m_hideLengths);
        m_notice = new QCheckBox(tr("Add a n&otice under each sheet's heading:"), share);
        m_notice->setChecked(saved.notice);
        shareLayout->addWidget(m_notice);
        m_noticeText = new QLineEdit(saved.noticeText, share);
        m_noticeText->setAccessibleName(tr("Notice text"));
        m_noticeText->setToolTip(tr("{year} is this year; {company} is the harness's copyright owner (Harness panel), "
                                    "else the company name in Edit > Preferences > Printing. With neither, the "
                                    "copyright part is left out."));
        m_noticeText->setEnabled(saved.notice);
        connect(m_notice, &QCheckBox::toggled, m_noticeText, &QWidget::setEnabled);
        shareLayout->addWidget(m_noticeText);
        layout->addWidget(share);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    updateOk();
}

void ExportOptionsDialog::updateOk()
{
    if (!m_layout)
        return;
    PdfExportOptions chosen;
    applyTo(chosen);
    m_ok->setEnabled(chosen.anySheet());
    m_noSheets->setVisible(!chosen.anySheet());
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
    if (m_hidePartNumbers) {
        options.hidePartNumbers = m_hidePartNumbers->isChecked();
        options.hideManufacturers = m_hideManufacturers->isChecked();
        options.hideLengths = m_hideLengths->isChecked();
        options.notice = m_notice->isChecked();
        options.noticeText = m_noticeText->text().trimmed().isEmpty() ? defaultNoticeText() : m_noticeText->text();
    }
    if (m_layout) {
        options.layout = m_layout->isChecked();
        options.schematic = m_schematic->isChecked();
        options.cutList = m_cutList->isChecked();
        options.pinouts = m_pinouts->isChecked();
    }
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
    if (m_hidePartNumbers) {
        settings.setValue(QLatin1StringView(kHidePartNumbersKey), m_hidePartNumbers->isChecked());
        settings.setValue(QLatin1StringView(kHideManufacturersKey), m_hideManufacturers->isChecked());
        settings.setValue(QLatin1StringView(kHideLengthsKey), m_hideLengths->isChecked());
        settings.setValue(QLatin1StringView(kNoticeKey), m_notice->isChecked());
        settings.setValue(QLatin1StringView(kNoticeTextKey), m_noticeText->text());
    }
    if (m_layout) {
        settings.setValue(QLatin1StringView(kLayoutKey), m_layout->isChecked());
        settings.setValue(QLatin1StringView(kSchematicKey), m_schematic->isChecked());
        settings.setValue(QLatin1StringView(kCutListKey), m_cutList->isChecked());
        settings.setValue(QLatin1StringView(kPinoutsKey), m_pinouts->isChecked());
    }
}

void ExportOptionsDialog::accept()
{
    if (m_ok && !m_ok->isEnabled())
        return; // no sheet chosen (Enter with OK disabled)
    save();
    QDialog::accept();
}

void ExportOptionsDialog::applyTitleBlockPreferences(PdfExportOptions &options)
{
    const QString path = preferences::titleBlockLogoPath();
    options.logo = path.isEmpty() ? QImage() : QImage(path);
    options.companyText = preferences::titleBlockText();
    options.companyName = preferences::companyName();
}

void ExportOptionsDialog::applySaved(PdfExportOptions &options)
{
    const QSettings settings;
    // The key of 0.1.3's first "Notes box" check box: a choice made then carries over.
    options.description = settings.value(QLatin1StringView(kNotesKey), PdfExportOptions{}.description).toBool();
    options.bom = settings.value(QLatin1StringView(kBomKey), PdfExportOptions{}.bom).toBool();
    options.flagNotes = settings.value(QLatin1StringView(kFlagNotesKey), PdfExportOptions{}.flagNotes).toBool();
    options.layout = settings.value(QLatin1StringView(kLayoutKey), PdfExportOptions{}.layout).toBool();
    options.schematic = settings.value(QLatin1StringView(kSchematicKey), PdfExportOptions{}.schematic).toBool();
    options.cutList = settings.value(QLatin1StringView(kCutListKey), PdfExportOptions{}.cutList).toBool();
    options.pinouts = settings.value(QLatin1StringView(kPinoutsKey), PdfExportOptions{}.pinouts).toBool();
    options.hidePartNumbers = settings.value(QLatin1StringView(kHidePartNumbersKey), false).toBool();
    options.hideManufacturers = settings.value(QLatin1StringView(kHideManufacturersKey), false).toBool();
    options.hideLengths = settings.value(QLatin1StringView(kHideLengthsKey), false).toBool();
    options.notice = settings.value(QLatin1StringView(kNoticeKey), false).toBool();
    options.noticeText = settings.value(QLatin1StringView(kNoticeTextKey)).toString();
    if (options.noticeText.trimmed().isEmpty())
        options.noticeText = defaultNoticeText();
    // Settings left with no sheet at all (edited by hand): the full package rather than nothing.
    if (!options.anySheet()) {
        const PdfExportOptions defaults;
        options.layout = defaults.layout;
        options.schematic = defaults.schematic;
        options.cutList = defaults.cutList;
        options.pinouts = defaults.pinouts;
    }
}

} // namespace tbh::app
