// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/SpliceCoveringEditor.h"

#include <QComboBox>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QSignalBlocker>

namespace tbh::app {

namespace {

// "Covering" -> "New splice covering"; "Auto picks" -> "New splice Auto picks".
QString accessible(const QString &prefix, const QString &name)
{
    if (prefix.isEmpty())
        return name;
    return prefix + (name.startsWith(u"Covering") ? name.left(1).toLower() + name.mid(1) : name);
}

} // namespace

SpliceCoveringEditor::SpliceCoveringEditor(const QString &namePrefix, QWidget *parent, QFormLayout *into)
    : QWidget(parent)
    , m_kind(new QComboBox(this))
    , m_part(new QComboBox(this))
    , m_text(new QLineEdit(this))
    , m_length(new QLineEdit(this))
    , m_lengthUnits(new QLabel(this))
    , m_autoPick(new QComboBox(this))
    , m_fit(new QLabel(this))
{
    m_kind->addItem(tr("None"), int(SpliceCoveringKind::None));
    m_kind->addItem(tr("Heat shrink"), int(SpliceCoveringKind::HeatShrink));
    m_kind->addItem(tr("Tape"), int(SpliceCoveringKind::Tape));
    m_kind->addItem(tr("Other"), int(SpliceCoveringKind::Other));
    m_kind->setAccessibleName(accessible(namePrefix, tr("Covering")));
    m_kind->setToolTip(tr("What goes over the splice. It is counted in the bill of materials and cut list."));
    m_part->setAccessibleName(accessible(namePrefix, tr("Covering part")));
    m_part->setToolTip(tr("A sleeving entry from the parts library. Auto picks the smallest heat shrink that goes "
                          "over the wires at the splice and grips them when shrunk."));
    m_text->setAccessibleName(accessible(namePrefix, tr("Covering text")));
    m_text->setPlaceholderText(tr("e.g. vinyl tape, half-lapped"));
    m_text->setToolTip(tr("What to use when it is not in the parts library, or more detail. Printed as typed."));
    m_length->setAccessibleName(accessible(namePrefix, tr("Covering length")));
    auto *validator = new QDoubleValidator(0.001, 1e5, 3, this);
    validator->setNotation(QDoubleValidator::StandardNotation);
    m_length->setValidator(validator);
    m_length->setToolTip(tr("The length of one piece over the splice."));
    m_autoPick->addItem(tr("Either"), int(ShrinkPick::Either));
    m_autoPick->addItem(tr("Adhesive-lined"), int(ShrinkPick::AdhesiveLined));
    m_autoPick->addItem(tr("Standard"), int(ShrinkPick::Standard));
    m_autoPick->setAccessibleName(accessible(namePrefix, tr("Auto picks")));
    m_autoPick->setToolTip(tr("Which heat shrink Auto may pick: lined with adhesive, without, or either. Mark "
                              "adhesive-lined heat shrink in the parts library."));
    m_fit->setAccessibleName(accessible(namePrefix, tr("Covering fit")));
    m_fit->setWordWrap(true);
    m_fit->hide();

    // In the caller's form (fields line up with its rows), or a form of its own.
    QFormLayout *form = into;
    if (!form) {
        form = new QFormLayout(this);
        form->setContentsMargins(0, 0, 0, 0);
    } else {
        hide(); // the controls live in the caller's form; this widget only owns the logic
    }
    form->addRow(tr("Co&vering:"), m_kind);
    form->addRow(tr("Covering pa&rt:"), m_part);
    form->addRow(tr("Covering te&xt:"), m_text);
    auto *lengthRow = new QHBoxLayout;
    lengthRow->addWidget(m_length, 1);
    lengthRow->addWidget(m_lengthUnits);
    auto *lengthLabel = new QLabel(tr("Covering len&gth:"), this);
    lengthLabel->setBuddy(m_length); // a layout row's text label has no buddy: "&" would show
    form->addRow(lengthLabel, lengthRow);
    form->addRow(tr("Auto pic&ks:"), m_autoPick);
    form->addRow(m_fit);

    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] {
        const auto kind = SpliceCoveringKind(m_kind->currentData().toInt());
        if (kind == m_covering.kind)
            return;
        // A heat shrink part is not tape, and the other way round: the part starts empty
        // (heat shrink: Auto). The text and length stay.
        m_covering.kind = kind;
        m_covering.sleevingId.clear();
        fillParts();
        updateEnabled();
        emit edited(tr("Set splice covering"));
    });
    connect(m_part, &QComboBox::currentIndexChanged, this, [this] {
        const QString id = m_part->currentData().toString();
        if (id == m_covering.sleevingId)
            return;
        m_covering.sleevingId = id;
        updateEnabled();
        emit edited(tr("Set splice covering part"));
    });
    connect(m_text, &QLineEdit::editingFinished, this, [this] {
        const QString text = m_text->text().trimmed();
        if (text == m_covering.text)
            return;
        m_covering.text = text;
        emit edited(tr("Set splice covering text"));
    });
    connect(m_length, &QLineEdit::editingFinished, this, [this] {
        bool ok = false;
        const double value = QLocale().toDouble(m_length->text(), &ok);
        if (!ok || value <= 0)
            return;
        if (m_length->text() == m_shownLength)
            return; // unchanged (the shown text is rounded)
        m_shownLength = m_length->text();
        m_covering.lengthMm = unitsToMm(value, m_units);
        emit edited(tr("Set splice covering length"));
    });
    connect(m_autoPick, &QComboBox::currentIndexChanged, this, [this] {
        const auto pick = ShrinkPick(m_autoPick->currentData().toInt());
        if (pick == m_covering.autoPick)
            return;
        m_covering.autoPick = pick;
        emit edited(tr("Set splice covering Auto pick"));
    });
    setCovering({});
}

void SpliceCoveringEditor::setLibrary(const Library *library)
{
    m_library = library;
    fillParts();
}

void SpliceCoveringEditor::setUnits(Units units)
{
    m_units = units;
    setCovering(m_covering);
}

void SpliceCoveringEditor::setCovering(const SpliceCovering &covering)
{
    m_covering = covering;
    const QSignalBlocker b1(m_kind), b2(m_text), b3(m_length), b4(m_autoPick);
    m_kind->setCurrentIndex(m_kind->findData(int(covering.kind)));
    m_text->setText(covering.text);
    m_length->setText(QLocale().toString(mmToUnits(covering.lengthMm, m_units), 'f', m_units == Units::Inches ? 2 : 1));
    m_shownLength = m_length->text();
    m_lengthUnits->setText(unitsSymbol(m_units));
    m_autoPick->setCurrentIndex(m_autoPick->findData(int(covering.autoPick)));
    fillParts();
    updateEnabled();
}

SpliceCovering SpliceCoveringEditor::covering() const
{
    // As shown, including text typed but not yet confirmed (Preferences reads it on OK).
    SpliceCovering covering = m_covering;
    covering.text = m_text->text().trimmed();
    // The length only when changed: the shown text is rounded (40 mm shows as 1.57 in).
    bool ok = false;
    const double value = QLocale().toDouble(m_length->text(), &ok);
    if (m_length->text() != m_shownLength && ok && value > 0)
        covering.lengthMm = unitsToMm(value, m_units);
    return covering;
}

void SpliceCoveringEditor::setFitText(const QString &text)
{
    m_fit->setText(text);
    m_fit->setVisible(!text.isEmpty());
}

void SpliceCoveringEditor::fillParts()
{
    const QSignalBlocker blocker(m_part);
    m_part->clear();
    const bool shrink = m_covering.kind == SpliceCoveringKind::HeatShrink;
    m_part->addItem(shrink ? tr("Auto") : tr("(none: use the text)"), QString());
    if (m_library) {
        for (const Sleeving &s : m_library->sleevings) {
            if (shrink && s.kind != SleevingKind::HeatShrink)
                continue;
            QString name = s.family + u' ' + s.sizeLabel;
            if (s.adhesiveLined)
                name += tr(" (adhesive-lined)");
            m_part->addItem(name.trimmed(), s.id);
        }
    }
    int index = m_part->findData(m_covering.sleevingId);
    if (index < 0) { // not in the library (any more): shown as such, kept
        m_part->addItem(tr("%1 (not in library)").arg(m_covering.sleevingId), m_covering.sleevingId);
        index = m_part->count() - 1;
    }
    m_part->setCurrentIndex(index);
}

void SpliceCoveringEditor::updateEnabled()
{
    const bool any = m_covering.kind != SpliceCoveringKind::None;
    m_part->setEnabled(any);
    m_text->setEnabled(any);
    m_length->setEnabled(any);
    m_autoPick->setEnabled(m_covering.kind == SpliceCoveringKind::HeatShrink && m_covering.sleevingId.isEmpty());
}

} // namespace tbh::app
