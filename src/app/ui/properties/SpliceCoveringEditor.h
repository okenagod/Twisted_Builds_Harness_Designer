// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QWidget>

class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;

namespace tbh::app {

// Splice covering (Phase 12, Dale): the controls for what goes over a splice. Used by the
// splice's Properties panel and by Preferences > Splices (the covering new splices get).
// - Covering: None / Heat shrink / Tape / Other.
// - Part: heat shrink: Auto, then the library's heat shrink; tape / other: none (text only),
//   then every library sleeving entry.
// - Text: what to use when no library part is chosen (or more detail).
// - Length: one piece per splice, in `units`.
// - Auto picks: Either / Adhesive-lined / Standard (heat shrink set to Auto only).
// Accessible names are "Covering", "Covering part", "Covering text", "Covering length",
// "Auto picks" and "Covering fit"; with a prefix (e.g. "New splice "), "New splice covering",
// "New splice covering part", ... and "New splice Auto picks".
class SpliceCoveringEditor : public QWidget
{
    Q_OBJECT

public:
    // `into`: add the rows to this form (so the fields line up with the form's other rows)
    // instead of a form of its own.
    explicit SpliceCoveringEditor(const QString &namePrefix = QString(), QWidget *parent = nullptr,
                                  QFormLayout *into = nullptr);

    // The library whose sleeving entries are offered (nullptr = none); refills the part list.
    void setLibrary(const Library *library);
    void setUnits(Units units);
    // Shows `covering` without emitting edited().
    void setCovering(const SpliceCovering &covering);
    SpliceCovering covering() const;
    // The line under the controls (how the part fits); hidden when empty.
    void setFitText(const QString &text);

signals:
    // The user changed something; `what` names it for the undo step.
    void edited(const QString &what);

private:
    void fillParts();
    void updateEnabled();

    const Library *m_library = nullptr;
    Units m_units = Units::Inches;
    SpliceCovering m_covering;
    QComboBox *m_kind;
    QComboBox *m_part;
    QLineEdit *m_text;
    QLineEdit *m_length;
    QLabel *m_lengthUnits;
    QString m_shownLength; // the length text as last shown or confirmed
    QComboBox *m_autoPick;
    QLabel *m_fit;
};

} // namespace tbh::app
