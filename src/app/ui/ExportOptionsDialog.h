// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Options asked before exporting or printing sheets: the page size (PDF export) and which
// sections the build package includes. The choices are remembered (QSettings "export/...").

#include "print/PdfExport.h"

#include <QDialog>
#include <QPageSize>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace tbh::app {

class ExportOptionsDialog : public QDialog
{
    Q_OBJECT

public:
    // `pageSize`: show the page size list, starting at that size. `sections`: show the
    // build package's section check boxes (not for the cut list alone).
    ExportOptionsDialog(const QString &title, std::optional<QPageSize::PageSizeId> pageSize, bool sections,
                        QWidget *parent = nullptr);

    QPageSize::PageSizeId pageSize() const;
    // The section choices into `options`.
    void applyTo(PdfExportOptions &options) const;
    // Remembers the choices (page size and sections). Called on accept().
    void save() const;
    void accept() override;

    // The remembered section choices into `options` (defaults: today's sheets).
    static void applySaved(PdfExportOptions &options);
    // The title block logo and text from Preferences into `options` (a logo file that cannot
    // be read is left out).
    static void applyTitleBlockPreferences(PdfExportOptions &options);

private:
    QComboBox *m_pageSize = nullptr;
    void updateOk();

    QCheckBox *m_notes = nullptr;
    QCheckBox *m_bom = nullptr;
    QCheckBox *m_flagNotes = nullptr;
    // Phase 9 A: which sheets the build package has (with m_bom).
    QCheckBox *m_layout = nullptr;
    QCheckBox *m_schematic = nullptr;
    QCheckBox *m_cutList = nullptr;
    QCheckBox *m_pinouts = nullptr;
    QLabel *m_noSheets = nullptr;
    // Phase 9 D: share-safe copies.
    QCheckBox *m_hidePartNumbers = nullptr;
    QCheckBox *m_hideManufacturers = nullptr;
    QCheckBox *m_hideLengths = nullptr;
    QCheckBox *m_notice = nullptr;
    QLineEdit *m_noticeText = nullptr;
    QPushButton *m_ok = nullptr;
};

} // namespace tbh::app
