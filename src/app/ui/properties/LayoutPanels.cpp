// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/LayoutPanels.h"

#include "Document.h"
#include "calc/Bundle.h"
#include "calc/PhotoMeasure.h"
#include "calc/Protection.h"
#include "calc/WireLength.h"
#include "commands/EntityCommands.h"
#include "commands/UndoBatch.h"
#include "model/Queries.h"
#include "ui/Format.h"
#include "ui/LengthFeedback.h"
#include "ui/properties/PanelWidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QGroupBox>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>

namespace tbh::app {

// ---- SegmentPanel -------------------------------------------------------------------

SegmentPanel::SegmentPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_length(new QLineEdit(this))
    , m_units(new QLabel(this))
    , m_label(new QLineEdit(this))
    , m_wireCount(new QLabel(this))
    , m_wires(new QListWidget(this))
    , m_bundle(new QLabel(this))
    , m_bundleNote(new QLabel(this))
    , m_family(new QComboBox(this))
    , m_size(new QComboBox(this))
    , m_fit(new QLabel(this))
    , m_recommendation(new QLabel(this))
    , m_useRecommended(new QPushButton(tr("Use"), this))
    , m_addOnSleeving(new QCheckBox(tr("A&dded in this build (count in BOM)"), this))
    , m_photo(new QGroupBox(tr("Measured on the Photo"), this))
    , m_reference(new QComboBox(m_photo))
    , m_photoExtra(new QLineEdit(m_photo))
    , m_photoLength(new QLabel(m_photo))
    , m_usePhotoLength(new QPushButton(tr("Use Measured Length"), m_photo))
    , m_layers(new QListWidget(this))
    , m_layerForm(new QWidget(this))
    , m_layerSleeving(new QComboBox(m_layerForm))
    , m_layerFrom(new QComboBox(m_layerForm))
    , m_layerOffset(new QLineEdit(m_layerForm))
    , m_layerLength(new QLineEdit(m_layerForm))
    , m_layerUnder(new QLineEdit(m_layerForm))
    , m_layerCut(new QLineEdit(m_layerForm))
    , m_layerReason(new QLineEdit(m_layerForm))
    , m_layerFit(new QLabel(m_layerForm))
    , m_removeLayer(new QPushButton(tr("Remove Layer"), this))
{
    m_length->setPlaceholderText(tr("enter the branch length"));
    m_length->setToolTip(tr("Measured branch length. The drawing is not to scale; this value is used "
                            "for wire lengths."));
    m_label->setPlaceholderText(tr("optional, e.g. Trunk"));
    m_length->setAccessibleName(tr("Segment length"));
    m_wires->setAccessibleName(tr("Wires through this segment"));
    m_family->setAccessibleName(tr("Sleeving type"));
    m_size->setAccessibleName(tr("Sleeving size"));
    auto *lengthRow = new QHBoxLayout;
    lengthRow->addWidget(m_length, 1);
    lengthRow->addWidget(m_units);
    auto *form = new QFormLayout;
    form->addRow(tr("Length:"), lengthRow);
    form->addRow(tr("&Label:"), m_label);
    QFont bold = m_bundle->font();
    bold.setBold(true);
    m_bundle->setFont(bold);
    for (QLabel *label : {m_bundleNote, m_fit, m_recommendation})
        label->setWordWrap(true);
    m_bundle->setToolTip(tr("Bundle diameter D = sqrt(sum of wire OD\u00b2 / packing factor)."));
    form->addRow(tr("Bundle:"), m_bundle);
    form->addRow(m_bundleNote);

    auto *sleeving = new QGroupBox(tr("Sleeving"), this);
    auto *sleevingForm = new QFormLayout(sleeving);
    sleevingForm->addRow(tr("Type:"), m_family);
    sleevingForm->addRow(tr("Size:"), m_size);
    sleevingForm->addRow(m_fit);
    sleevingForm->addRow(m_recommendation);
    auto *useRow = new QHBoxLayout;
    useRow->addStretch();
    useRow->addWidget(m_useRecommended);
    sleevingForm->addRow(useRow);
    m_useRecommended->setText(tr("Use Recommended Size"));
    m_addOnSleeving->setToolTip(tr("This segment carries only factory wires, so its sleeving is taken to be the "
                                   "factory harness's own and is left out of the BOM. Check this when the "
                                   "build adds it, e.g. over a cut and splice into the factory harness."));
    sleevingForm->addRow(m_addOnSleeving);

    m_reference->setAccessibleName(tr("Photo reference"));
    m_reference->setToolTip(tr("The reference length that gives the photo's scale here. Pick one about as far "
                               "from the camera as this segment."));
    m_photoExtra->setAccessibleName(tr("Length not visible on the photo"));
    m_photoExtra->setPlaceholderText(tr("0"));
    m_photoExtra->setToolTip(tr("Added to the measured length, e.g. for a part behind the engine or a run "
                                "towards the camera."));
    m_photoLength->setWordWrap(true);
    auto *photoForm = new QFormLayout(m_photo);
    photoForm->addRow(tr("Reference:"), m_reference);
    photoForm->addRow(tr("Hidden part:"), m_photoExtra);
    photoForm->addRow(m_photoLength);
    photoForm->addRow(m_usePhotoLength);
    connect(m_reference, &QComboBox::activated, this, &SegmentPanel::commitPhoto);
    connect(m_photoExtra, &QLineEdit::editingFinished, this, &SegmentPanel::commitPhoto);
    connect(m_usePhotoLength, &QPushButton::clicked, this, [this] {
        HarnessModel *model = m_document->model();
        const LayoutSegment *current = model->find<LayoutSegment>(m_id);
        const auto measured = current ? calc::measuredLengthMm(model->harness(), *current) : std::nullopt;
        if (!measured)
            return;
        LayoutSegment updated = *current;
        updated.lengthMm = *measured;
        m_document->undoStack()->push(
            new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Use measured length")));
    });

    // Protection layers over the sleeving.
    auto *layers = new QGroupBox(tr("Extra Layers"), this);
    layers->setToolTip(tr("More sleeving over this segment's sleeving, e.g. heat shrink or braid over part "
                          "of the branch. Listed inside to outside; each is counted in the BOM."));
    m_layers->setAccessibleName(tr("Protection layers"));
    m_layers->setMaximumHeight(90);
    m_layerSleeving->setAccessibleName(tr("Layer sleeving"));
    m_layerFrom->setAccessibleName(tr("Layer measured from"));
    m_layerOffset->setAccessibleName(tr("Layer gap from the end"));
    m_layerLength->setAccessibleName(tr("Layer covered length"));
    m_layerUnder->setAccessibleName(tr("Measured diameter under the layer"));
    m_layerCut->setAccessibleName(tr("Layer cut length"));
    m_layerReason->setAccessibleName(tr("Why the cut length differs"));
    m_layerOffset->setPlaceholderText(tr("0"));
    m_layerLength->setPlaceholderText(tr("to the other end"));
    m_layerUnder->setPlaceholderText(tr("the bundle"));
    m_layerCut->setPlaceholderText(tr("the covered length"));
    m_layerReason->setPlaceholderText(tr("e.g. shrinks 5 % in length"));
    m_layerOffset->setToolTip(tr("Gap between that end of the segment and the start of the layer."));
    m_layerUnder->setToolTip(tr("Diameter over the layers under this one, measured. Empty: the fit is "
                                "checked against the wire bundle only, so allow for the layers under it."));
    m_layerCut->setToolTip(tr("Length to cut, before waste, when it is not the covered length."));
    m_layerFit->setWordWrap(true);
    auto *layerForm = new QFormLayout(m_layerForm);
    layerForm->setContentsMargins(0, 0, 0, 0);
    layerForm->addRow(tr("Sleeving:"), m_layerSleeving);
    layerForm->addRow(tr("From:"), m_layerFrom);
    layerForm->addRow(tr("Gap:"), m_layerOffset);
    layerForm->addRow(tr("Covers:"), m_layerLength);
    layerForm->addRow(tr("Under Ø:"), m_layerUnder);
    layerForm->addRow(tr("Cut length:"), m_layerCut);
    layerForm->addRow(tr("Reason:"), m_layerReason);
    layerForm->addRow(m_layerFit);
    auto *addLayer = new QPushButton(tr("Add Layer"), this);
    auto *layerButtons = new QHBoxLayout;
    layerButtons->addWidget(addLayer);
    layerButtons->addWidget(m_removeLayer);
    layerButtons->addStretch();
    auto *layersLayout = new QVBoxLayout(layers);
    layersLayout->addWidget(m_layers);
    layersLayout->addLayout(layerButtons);
    layersLayout->addWidget(m_layerForm);
    connect(addLayer, &QPushButton::clicked, this, &SegmentPanel::addLayer);
    connect(m_removeLayer, &QPushButton::clicked, this, &SegmentPanel::removeLayer);
    connect(m_layers, &QListWidget::currentRowChanged, this, [this] { refresh(); });
    connect(m_layerSleeving, &QComboBox::activated, this, &SegmentPanel::commitLayer);
    connect(m_layerFrom, &QComboBox::activated, this, &SegmentPanel::commitLayer);
    for (QLineEdit *edit : {m_layerOffset, m_layerLength, m_layerUnder, m_layerCut, m_layerReason})
        connect(edit, &QLineEdit::editingFinished, this, &SegmentPanel::commitLayer);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_photo);
    layout->addWidget(sleeving);
    layout->addWidget(layers);
    layout->addWidget(m_wireCount);
    layout->addWidget(m_wires, 1);

    connect(m_family, &QComboBox::activated, this, [this] {
        m_familyChoice = m_family->currentData().toString();
        if (m_familyChoice->isEmpty())
            assignSleeving({}); // "None" removes the sleeving
        refresh();
    });
    connect(m_size, &QComboBox::activated, this, [this] {
        const QString id = m_size->currentData().toString();
        if (!id.isEmpty())
            assignSleeving(id);
    });
    connect(m_useRecommended, &QPushButton::clicked, this, [this] { assignSleeving(m_recommendedId); });
    connect(m_addOnSleeving, &QCheckBox::toggled, this, [this](bool checked) {
        HarnessModel *model = m_document->model();
        const LayoutSegment *current = model->find<LayoutSegment>(m_id);
        if (!current || current->addOnSleeving == checked)
            return;
        LayoutSegment updated = *current;
        updated.addOnSleeving = checked;
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(
            model, updated, checked ? tr("Count sleeving in BOM") : tr("Leave sleeving out of BOM")));
    });
    connect(m_length, &QLineEdit::editingFinished, this, &SegmentPanel::commit);
    connect(m_label, &QLineEdit::editingFinished, this, &SegmentPanel::commit);
    HarnessModel *model = document->model();
    // Wire usage depends on the whole graph; refresh on any change while visible.
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this] {
            if (isVisible())
                refresh();
        });
    connect(model, &HarnessModel::photoChanged, this, &SegmentPanel::refresh);
    connect(model, &HarnessModel::infoChanged, this, &SegmentPanel::refresh);
    connect(model, &HarnessModel::settingsChanged, this, &SegmentPanel::refresh);
    connect(model, &HarnessModel::libraryChanged, this, &SegmentPanel::refresh);
}

void SegmentPanel::assignSleeving(const QString &sleevingId)
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    if (!current || current->sleevingId == sleevingId)
        return;
    LayoutSegment updated = *current;
    updated.sleevingId = sleevingId;
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(
        model, updated, sleevingId.isEmpty() ? tr("Remove sleeving") : tr("Assign sleeving")));
}

void SegmentPanel::setSegment(const QString &id)
{
    if (id != m_id)
        m_familyChoice.reset();
    m_id = id;
    refresh();
}

void SegmentPanel::refresh()
{
    const Harness &h = m_document->model()->harness();
    const LayoutSegment *s = m_document->model()->find<LayoutSegment>(m_id);
    if (!s)
        return;
    const QSignalBlocker b1(m_length), b2(m_label);
    m_length->setText(s->lengthMm > 0 ? formatLength(s->lengthMm, h.info.units, false) : QString());
    m_units->setText(unitsSymbol(h.info.units));
    m_label->setText(s->label);
    const auto allUsage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    const auto usage = allUsage.value(m_id);
    {
        const QSignalBlocker b3(m_addOnSleeving);
        m_addOnSleeving->setChecked(s->addOnSleeving);
        m_addOnSleeving->setVisible(calc::factoryOnlyParts(h, allUsage).segmentIds.contains(m_id));
    }
    m_wireCount->setText(tr("%n wire(s) pass through this segment:", nullptr, int(usage.size())));
    m_wires->clear();
    for (const QString &wireId : usage) {
        if (const Wire *w = m_document->model()->find<Wire>(wireId))
            m_wires->addItem(describeWire(h, *w));
    }

    // Bundle diameter (plan 8.2).
    const Library &library = m_document->model()->library();
    const Units units = h.info.units;
    const calc::BundleDiameter bundle = calc::bundleDiameter(h, library, usage);
    m_bundle->setText(tr("\u00d8 %1").arg(formatLength(bundle.diameterMm, units)));
    m_bundleNote->setVisible(!bundle.estimatedWireIds.empty());
    m_bundleNote->setText(tr("~ %n wire(s) have no outer diameter in the parts library for their type and "
                             "gauge; their size is estimated from the gauge.",
                             nullptr, int(bundle.estimatedWireIds.size())));

    // Sleeving (plan 8.3). Family: the assigned sleeving's, else the user's pick, else the first.
    const Sleeving *assigned = library.sleeving(s->sleevingId);
    const QStringList families = library.sleevingFamilies();
    QString family;
    if (m_familyChoice && (m_familyChoice->isEmpty() || families.contains(*m_familyChoice)))
        family = *m_familyChoice;
    else if (assigned)
        family = assigned->family;
    else if (!families.isEmpty())
        family = families.first();
    const QSignalBlocker b3(m_family), b4(m_size);
    m_family->clear();
    m_family->addItem(tr("None"), QString());
    for (const QString &f : families)
        m_family->addItem(f, f);
    m_family->setCurrentIndex(std::max(0, m_family->findData(family)));

    m_size->clear();
    std::vector<const Sleeving *> sizes;
    for (const Sleeving &entry : library.sleevings) {
        if (entry.family == family)
            sizes.push_back(&entry);
    }
    std::sort(sizes.begin(), sizes.end(),
              [](const Sleeving *a, const Sleeving *b) { return a->innerDiameterMm < b->innerDiameterMm; });
    m_size->addItem(family.isEmpty() ? QString() : tr("Choose a size"), QString());
    for (const Sleeving *entry : sizes) {
        QString text = tr("%1 (%2 inside)").arg(entry->sizeLabel, formatLength(entry->innerDiameterMm, units));
        if (entry->approximate)
            text += tr(" - approx.");
        m_size->addItem(text, entry->id);
    }
    m_size->setCurrentIndex(std::max(0, m_size->findData(s->sleevingId)));
    m_size->setEnabled(!family.isEmpty());

    const double margin = h.settings.sleevingDiameterMarginPercent;
    m_fit->setVisible(assigned != nullptr);
    if (assigned) {
        switch (calc::checkSleeving(*assigned, bundle.diameterMm, margin)) {
        case calc::SleevingFit::Fits:
            m_fit->setText(tr("Assigned %1 %2 fits.").arg(assigned->family, assigned->sizeLabel));
            break;
        case calc::SleevingFit::TooSmall:
            m_fit->setText(tr("Assigned %1 %2 is too small for this bundle.").arg(assigned->family, assigned->sizeLabel));
            break;
        case calc::SleevingFit::ShrinkTooLoose:
            m_fit->setText(tr("Assigned %1 %2 fits over the bundle but will not shrink tight on it.")
                               .arg(assigned->family, assigned->sizeLabel));
            break;
        }
    }

    m_recommendedId.clear();
    if (family.isEmpty() || usage.empty()) {
        m_recommendation->setText(usage.empty() ? tr("No wires pass through this segment yet.")
                                                : tr("Pick a sleeving type to get a size recommendation."));
    } else {
        const calc::SleevingRecommendation rec = calc::recommendSleeving(library, family, bundle.diameterMm, margin);
        const QString needed = formatLength(rec.requiredInnerDiameterMm, units);
        if (!rec.sleeving) {
            m_recommendation->setText(tr("Nothing in %1 is big enough (needs %2 inside).").arg(family, needed));
        } else {
            m_recommendedId = rec.sleeving->id;
            QString text = tr("Recommended: %1 (needs %2 inside, %3 % margin).")
                               .arg(rec.sleeving->sizeLabel, needed)
                               .arg(QLocale().toString(margin));
            if (rec.fit == calc::SleevingFit::ShrinkTooLoose)
                text += QLatin1Char(' ') + tr("It will not shrink tight on this bundle.");
            if (rec.sleeving->approximate)
                text += QLatin1Char(' ') + tr("Catalog size is approximate.");
            m_recommendation->setText(text);
        }
    }
    m_useRecommended->setEnabled(!m_recommendedId.isEmpty() && m_recommendedId != s->sleevingId);
    refreshLayers(*s, bundle.diameterMm);
    refreshPhoto(*s);
}

void SegmentPanel::refreshPhoto(const LayoutSegment &segment)
{
    const Harness &h = m_document->model()->harness();
    const Units units = h.info.units;
    m_photo->setVisible(h.photo.has_value());
    if (!h.photo)
        return;
    const QSignalBlocker b1(m_reference), b2(m_photoExtra);
    m_reference->clear();
    m_reference->addItem(tr("Not measured on the photo"), QString());
    for (const PhotoReference &r : h.photo->references)
        m_reference->addItem(tr("%1: %2").arg(r.name, formatLength(r.lengthMm, units)), r.id);
    if (!segment.photoReferenceId.isEmpty() && m_reference->findData(segment.photoReferenceId) < 0)
        m_reference->addItem(tr("(deleted reference)"), segment.photoReferenceId);
    m_reference->setCurrentIndex(m_reference->findData(segment.photoReferenceId));
    const bool measuredHere = !segment.photoReferenceId.isEmpty();
    m_photoExtra->setEnabled(measuredHere);
    m_photoExtra->setText(segment.photoExtraMm != 0 ? formatLength(segment.photoExtraMm, units, false) : QString());
    const auto measured = calc::measuredLengthMm(h, segment);
    const bool follows = calc::followsPhoto(h, segment);
    m_usePhotoLength->setVisible(measured && !follows);
    m_photoLength->setVisible(measuredHere);
    if (!measured)
        m_photoLength->setText(tr("Its reference is gone, so the length no longer follows the photo. Pick another one."));
    else if (follows)
        m_photoLength->setText(tr("An estimate: a photo does not show depth. The length follows the route; type "
                                  "another length above to replace it."));
    else
        m_photoLength->setText(tr("The photo says %1; the length above was typed.").arg(formatLength(*measured, units)));
}

void SegmentPanel::commitPhoto()
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    if (!current)
        return;
    const Units units = model->harness().info.units;
    LayoutSegment updated = *current;
    updated.photoReferenceId = m_reference->currentData().toString();
    const QString shown =
        current->photoExtraMm != 0 ? formatLength(current->photoExtraMm, units, false) : QString();
    if (const QString text = m_photoExtra->text().trimmed(); text != shown) {
        if (text.isEmpty())
            updated.photoExtraMm = 0;
        else if (const auto mm = readTypedLength(m_photoExtra, units))
            updated.photoExtraMm = *mm;
    }
    if (updated.photoReferenceId.isEmpty())
        updated.photoExtraMm = 0; // the length stays as an entered one
    if (updated == *current) {
        refresh(); // put back text that did not parse
        return;
    }
    updated.lengthMm = calc::measuredLengthMm(model->harness(), updated).value_or(updated.lengthMm);
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Measure on the photo")));
}

namespace {

// "J1", "splice S1", "branch point": what is at a segment's end.
QString nodeName(const Harness &h, const QString &nodeId)
{
    const auto node = std::find_if(h.layoutNodes.begin(), h.layoutNodes.end(),
                                   [&](const LayoutNode &n) { return n.id == nodeId; });
    if (node == h.layoutNodes.end())
        return {};
    for (const Connector &c : h.connectors) {
        if (c.id == node->refId)
            return c.label;
    }
    for (const Splice &s : h.splices) {
        if (s.id == node->refId)
            return s.label.isEmpty() ? SegmentPanel::tr("splice") : SegmentPanel::tr("splice %1").arg(s.label);
    }
    for (const FreeEnd &f : h.freeEnds) {
        if (f.id == node->refId)
            return describeFreeEnd(f);
    }
    return SegmentPanel::tr("branch point");
}

} // namespace

// ---- SegmentsSleevingPanel -----------------------------------------------------------

namespace {
const QString kNearestReference = QStringLiteral("*nearest"); // no reference id: those are UUIDs
}

SegmentsSleevingPanel::SegmentsSleevingPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_summary(new QLabel(this))
    , m_bundle(new QLabel(this))
    , m_family(new QComboBox(this))
    , m_size(new QComboBox(this))
    , m_mixed(new QLabel(this))
    , m_fit(new QLabel(this))
    , m_recommendation(new QLabel(this))
    , m_useRecommended(new QPushButton(tr("Use Recommended Size"), this))
    , m_photo(new QGroupBox(tr("Measured on the Photo"), this))
    , m_reference(new QComboBox(m_photo))
    , m_photoState(new QLabel(m_photo))
    , m_useMeasured(new QPushButton(tr("Use Measured Lengths"), m_photo))
{
    m_reference->setObjectName(QStringLiteral("segmentsReference"));
    m_reference->setAccessibleName(tr("Photo reference for the selected segments"));
    m_reference->setToolTip(tr("Measures all the selected segments on the photo with this reference. Lengths already "
                               "typed stay until you press Use Measured Lengths."));
    m_photoState->setObjectName(QStringLiteral("segmentsPhotoState"));
    m_photoState->setWordWrap(true);
    m_useMeasured->setObjectName(QStringLiteral("segmentsUseMeasured"));
    auto *photoForm = new QFormLayout(m_photo);
    photoForm->addRow(tr("Reference:"), m_reference);
    photoForm->addRow(m_photoState);
    photoForm->addRow(m_useMeasured);
    connect(m_reference, &QComboBox::activated, this,
            [this] { assignReference(m_reference->currentData().toString()); });
    connect(m_useMeasured, &QPushButton::clicked, this, &SegmentsSleevingPanel::useMeasuredLengths);
    m_family->setAccessibleName(tr("Sleeving type for the selected segments"));
    m_size->setAccessibleName(tr("Sleeving size for the selected segments"));
    m_family->setObjectName(QStringLiteral("segmentsSleevingFamily"));
    m_size->setObjectName(QStringLiteral("segmentsSleevingSize"));
    m_useRecommended->setObjectName(QStringLiteral("segmentsUseRecommended"));
    m_mixed->setObjectName(QStringLiteral("segmentsMixed"));
    QFont bold = m_summary->font();
    bold.setBold(true);
    m_summary->setFont(bold);
    for (QLabel *label : {m_summary, m_bundle, m_mixed, m_fit, m_recommendation})
        label->setWordWrap(true);
    m_mixed->setEnabled(false);
    auto *sleeving = new QGroupBox(tr("Sleeving"), this);
    sleeving->setToolTip(tr("One sleeving for all the selected segments. Where they meet at a splice or a bend "
                            "they are one piece in the BOM."));
    auto *form = new QFormLayout(sleeving);
    form->addRow(tr("Type:"), m_family);
    form->addRow(tr("Size:"), m_size);
    form->addRow(m_mixed);
    form->addRow(m_fit);
    form->addRow(m_recommendation);
    auto *useRow = new QHBoxLayout;
    useRow->addStretch();
    useRow->addWidget(m_useRecommended);
    form->addRow(useRow);
    auto *hint = new QLabel(tr("Select one segment for its length, label and extra layers."), this);
    hint->setWordWrap(true);
    hint->setEnabled(false);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_summary);
    layout->addWidget(m_bundle);
    layout->addWidget(m_photo);
    layout->addWidget(sleeving);
    layout->addWidget(hint);
    layout->addStretch();

    connect(m_family, &QComboBox::activated, this, [this] {
        m_familyChoice = m_family->currentData().toString();
        if (m_familyChoice->isEmpty())
            assignSleeving({}); // "None" removes the sleeving from all
        refresh();
    });
    connect(m_size, &QComboBox::activated, this, [this] {
        const QString id = m_size->currentData().toString();
        if (!id.isEmpty())
            assignSleeving(id);
    });
    connect(m_useRecommended, &QPushButton::clicked, this, [this] { assignSleeving(m_recommendedId); });
    HarnessModel *model = document->model();
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this] {
            if (isVisible())
                refresh();
        });
    connect(model, &HarnessModel::infoChanged, this, &SegmentsSleevingPanel::refresh);
    connect(model, &HarnessModel::photoChanged, this, &SegmentsSleevingPanel::refresh);
    connect(model, &HarnessModel::settingsChanged, this, &SegmentsSleevingPanel::refresh);
    connect(model, &HarnessModel::libraryChanged, this, &SegmentsSleevingPanel::refresh);
}

void SegmentsSleevingPanel::setSegments(const QSet<QString> &ids)
{
    QStringList sorted(ids.begin(), ids.end());
    sorted.sort();
    if (sorted != m_ids)
        m_familyChoice.reset();
    m_ids = sorted;
    refresh();
}

void SegmentsSleevingPanel::assignSleeving(const QString &sleevingId)
{
    HarnessModel *model = m_document->model();
    UndoBatch batch(m_document->undoStack(),
                    sleevingId.isEmpty() ? tr("Remove sleeving from %n segment(s)", nullptr, int(m_ids.size()))
                                         : tr("Assign sleeving to %n segment(s)", nullptr, int(m_ids.size())));
    for (const QString &id : std::as_const(m_ids)) {
        const LayoutSegment *current = model->find<LayoutSegment>(id);
        if (!current || current->sleevingId == sleevingId)
            continue;
        LayoutSegment updated = *current;
        updated.sleevingId = sleevingId;
        batch.push(std::make_unique<UpdateEntityCommand<LayoutSegment>>(model, updated, QString()));
    }
}

void SegmentsSleevingPanel::assignReference(const QString &referenceId)
{
    if (referenceId.isNull())
        return; // the "different references" line
    HarnessModel *model = m_document->model();
    {
        UndoBatch batch(m_document->undoStack(), tr("Measure %n segment(s) on the photo", nullptr, int(m_ids.size())));
        for (const QString &id : std::as_const(m_ids)) {
            const LayoutSegment *current = model->find<LayoutSegment>(id);
            if (!current)
                continue;
            const Harness &h = model->harness();
            LayoutSegment updated = *current;
            updated.photoReferenceId = referenceId;
            if (referenceId == kNearestReference) {
                const LayoutNode *a = model->find<LayoutNode>(current->nodeA);
                const LayoutNode *b = model->find<LayoutNode>(current->nodeB);
                const PhotoReference *nearest =
                    a && b ? calc::nearestReference(h, calc::splitRoute(a->position, b->position, current->via, 0.5).point)
                           : nullptr;
                if (!nearest)
                    continue;
                updated.photoReferenceId = nearest->id;
            }
            if (updated.photoReferenceId.isEmpty())
                updated.photoExtraMm = 0; // the length stays as an entered one
            else if (current->lengthMm <= 0 || calc::followsPhoto(h, *current))
                updated.lengthMm = calc::measuredLengthMm(h, updated).value_or(current->lengthMm);
            if (updated != *current)
                batch.push(std::make_unique<UpdateEntityCommand<LayoutSegment>>(model, updated, QString()));
        }
    }
    refresh();
}

void SegmentsSleevingPanel::useMeasuredLengths()
{
    HarnessModel *model = m_document->model();
    UndoBatch batch(m_document->undoStack(), tr("Use measured lengths"));
    for (const QString &id : std::as_const(m_ids)) {
        const LayoutSegment *current = model->find<LayoutSegment>(id);
        const auto measured = current ? calc::measuredLengthMm(model->harness(), *current) : std::nullopt;
        if (!measured || calc::followsPhoto(model->harness(), *current))
            continue;
        LayoutSegment updated = *current;
        updated.lengthMm = *measured;
        batch.push(std::make_unique<UpdateEntityCommand<LayoutSegment>>(model, updated, QString()));
    }
}

void SegmentsSleevingPanel::refreshPhoto(const std::vector<const LayoutSegment *> &segments)
{
    const Harness &h = m_document->model()->harness();
    m_photo->setVisible(h.photo.has_value());
    if (!h.photo)
        return;
    const QSignalBlocker blocker(m_reference);
    m_reference->clear();
    QString common = segments.front()->photoReferenceId;
    int measured = 0, typed = 0;
    bool mixed = false;
    for (const LayoutSegment *s : segments) {
        mixed = mixed || s->photoReferenceId != common;
        if (calc::followsPhoto(h, *s))
            ++measured;
        else if (calc::measuredLengthMm(h, *s))
            ++typed;
    }
    if (mixed)
        m_reference->addItem(tr("(different references)"), QVariant());
    m_reference->addItem(tr("Not measured on the photo"), QStringLiteral(""));
    if (h.photo->references.size() > 1)
        m_reference->addItem(tr("The nearest to each segment"), kNearestReference);
    for (const PhotoReference &r : h.photo->references)
        m_reference->addItem(tr("%1: %2").arg(r.name, formatLength(r.lengthMm, h.info.units)), r.id);
    if (!mixed && !common.isEmpty() && m_reference->findData(common) < 0)
        m_reference->addItem(tr("(deleted reference)"), common);
    m_reference->setCurrentIndex(mixed ? 0 : m_reference->findData(common.isEmpty() ? QStringLiteral("") : common));
    QStringList lines;
    if (measured)
        lines << tr("%n segment(s) have the measured length.", nullptr, measured);
    if (typed)
        lines << tr("%n segment(s) keep a typed length that differs from the photo.", nullptr, typed);
    m_photoState->setText(lines.join(u'\n'));
    m_photoState->setVisible(!lines.isEmpty());
    m_useMeasured->setVisible(typed > 0);
}

void SegmentsSleevingPanel::refresh()
{
    const Harness &h = m_document->model()->harness();
    const Library &library = m_document->model()->library();
    const Units units = h.info.units;
    std::vector<const LayoutSegment *> segments;
    for (const QString &id : std::as_const(m_ids)) {
        if (const LayoutSegment *s = m_document->model()->find<LayoutSegment>(id))
            segments.push_back(s);
    }
    if (segments.empty())
        return;

    double totalMm = 0;
    int withoutLength = 0;
    for (const LayoutSegment *s : segments) {
        totalMm += s->lengthMm;
        withoutLength += s->lengthMm <= 0;
    }
    QString summary = tr("%n segment(s) selected, %1 in all.", nullptr, int(segments.size()))
                          .arg(formatLength(totalMm, units));
    if (withoutLength)
        summary += QLatin1Char(' ') + tr("%n of them have no length yet.", nullptr, withoutLength);
    m_summary->setText(summary);
    refreshPhoto(segments);

    // Bundles: the largest decides the size; each is checked against the sleeving.
    const auto usage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    std::vector<double> bundles;
    double largest = 0;
    const LayoutSegment *largestSegment = nullptr;
    bool anyWires = false;
    for (const LayoutSegment *s : segments) {
        const auto wires = usage.value(s->id);
        anyWires = anyWires || !wires.empty();
        const double d = calc::bundleDiameter(h, library, wires).diameterMm;
        bundles.push_back(d);
        if (!largestSegment || d > largest) {
            largest = d;
            largestSegment = s;
        }
    }
    const QString where = largestSegment->label.isEmpty()
                              ? tr("%1 to %2").arg(nodeName(h, largestSegment->nodeA), nodeName(h, largestSegment->nodeB))
                              : largestSegment->label;
    m_bundle->setText(tr("Largest bundle: \u00d8 %1 (%2).").arg(formatLength(largest, units), where));

    // The sleeving they share, if they all have the same.
    QString common = segments.front()->sleevingId;
    bool mixed = false;
    for (const LayoutSegment *s : segments)
        mixed = mixed || s->sleevingId != common;
    if (mixed)
        common.clear();
    m_mixed->setVisible(mixed);
    m_mixed->setText(tr("The selected segments have different sleeving. Choosing a size sets it on all of them."));
    const Sleeving *assigned = library.sleeving(common);

    const QStringList families = library.sleevingFamilies();
    QString family;
    if (m_familyChoice && (m_familyChoice->isEmpty() || families.contains(*m_familyChoice)))
        family = *m_familyChoice;
    else if (assigned)
        family = assigned->family;
    else if (!families.isEmpty())
        family = families.first();
    const QSignalBlocker b1(m_family), b2(m_size);
    m_family->clear();
    m_family->addItem(tr("None"), QString());
    for (const QString &f : families)
        m_family->addItem(f, f);
    m_family->setCurrentIndex(std::max(0, m_family->findData(family)));
    m_size->clear();
    std::vector<const Sleeving *> sizes;
    for (const Sleeving &entry : library.sleevings) {
        if (entry.family == family)
            sizes.push_back(&entry);
    }
    std::sort(sizes.begin(), sizes.end(),
              [](const Sleeving *a, const Sleeving *b) { return a->innerDiameterMm < b->innerDiameterMm; });
    m_size->addItem(family.isEmpty() ? QString() : tr("Choose a size"), QString());
    for (const Sleeving *entry : sizes) {
        QString text = tr("%1 (%2 inside)").arg(entry->sizeLabel, formatLength(entry->innerDiameterMm, units));
        if (entry->approximate)
            text += tr(" - approx.");
        m_size->addItem(text, entry->id);
    }
    m_size->setCurrentIndex(std::max(0, m_size->findData(common)));
    m_size->setEnabled(!family.isEmpty());

    const double margin = h.settings.sleevingDiameterMarginPercent;
    m_fit->setVisible(assigned != nullptr);
    if (assigned) {
        int tooSmall = 0, loose = 0;
        for (double d : bundles) {
            const calc::SleevingFit fit = calc::checkSleeving(*assigned, d, margin);
            tooSmall += fit == calc::SleevingFit::TooSmall;
            loose += fit == calc::SleevingFit::ShrinkTooLoose;
        }
        QStringList lines;
        if (!tooSmall && !loose)
            lines << tr("Assigned %1 %2 fits every selected segment.").arg(assigned->family, assigned->sizeLabel);
        if (tooSmall)
            lines << tr("Assigned %1 %2 is too small for %n of the segments.", nullptr, tooSmall)
                         .arg(assigned->family, assigned->sizeLabel);
        if (loose)
            lines << tr("Assigned %1 %2 will not shrink tight on %n of the segments.", nullptr, loose)
                         .arg(assigned->family, assigned->sizeLabel);
        m_fit->setText(lines.join(u'\n'));
    }

    m_recommendedId.clear();
    if (family.isEmpty() || !anyWires) {
        m_recommendation->setText(!anyWires ? tr("No wires pass through these segments yet.")
                                            : tr("Pick a sleeving type to get a size recommendation."));
    } else {
        const calc::SleevingRecommendation rec = calc::recommendSleeving(library, family, largest, margin);
        const QString needed = formatLength(rec.requiredInnerDiameterMm, units);
        if (!rec.sleeving) {
            m_recommendation->setText(tr("Nothing in %1 is big enough (needs %2 inside).").arg(family, needed));
        } else {
            m_recommendedId = rec.sleeving->id;
            QString text = tr("Recommended for the largest bundle: %1 (needs %2 inside, %3 % margin).")
                               .arg(rec.sleeving->sizeLabel, needed)
                               .arg(QLocale().toString(margin));
            int loose = 0;
            for (double d : bundles)
                loose += calc::checkSleeving(*rec.sleeving, d, margin) == calc::SleevingFit::ShrinkTooLoose;
            if (loose)
                text += QLatin1Char(' ') + tr("It will not shrink tight on %n of the segments.", nullptr, loose);
            if (rec.sleeving->approximate)
                text += QLatin1Char(' ') + tr("Catalog size is approximate.");
            m_recommendation->setText(text);
        }
    }
    m_useRecommended->setEnabled(!m_recommendedId.isEmpty() && m_recommendedId != common);
}

void SegmentPanel::refreshLayers(const LayoutSegment &segment, double bundleMm)
{
    const Harness &h = m_document->model()->harness();
    const Library &library = m_document->model()->library();
    const Units units = h.info.units;
    const int selected = m_layers->currentRow();
    const QSignalBlocker b1(m_layers), b2(m_layerSleeving), b3(m_layerFrom), b4(m_layerOffset), b5(m_layerLength),
        b6(m_layerUnder), b7(m_layerCut), b8(m_layerReason);
    m_layers->clear();
    for (size_t i = 0; i < segment.protectionLayers.size(); ++i) {
        const ProtectionLayer &layer = segment.protectionLayers[i];
        const Sleeving *sleeving = library.sleeving(layer.sleevingId);
        const calc::CoveredSpan span = calc::protectionSpan(layer, segment.lengthMm);
        QString text = tr("%1. %2").arg(i + 1).arg(sleeving ? sleeving->family + u' ' + sleeving->sizeLabel
                                                            : tr("(choose sleeving)"));
        if (layer.lengthMm || layer.offsetMm != 0)
            text += tr(", %1 from %2").arg(formatLength(std::max(0.0, span.lengthMm()), units),
                                           layer.fromNodeB ? tr("end B") : tr("end A"));
        m_layers->addItem(text);
    }
    const int count = int(segment.protectionLayers.size());
    m_layers->setVisible(count > 0);
    m_layers->setCurrentRow(count == 0 ? -1 : std::clamp(selected, 0, count - 1));
    const int row = m_layers->currentRow();
    m_layerForm->setVisible(row >= 0);
    m_removeLayer->setEnabled(row >= 0);
    if (row < 0)
        return;
    const ProtectionLayer &layer = segment.protectionLayers[size_t(row)];

    m_layerSleeving->clear();
    m_layerSleeving->addItem(tr("Choose sleeving"), QString());
    for (const Sleeving &entry : library.sleevings) {
        QString text = tr("%1 %2").arg(entry.family, entry.sizeLabel);
        if (entry.approximate)
            text += tr(" - approx.");
        m_layerSleeving->addItem(text, entry.id);
    }
    m_layerSleeving->setCurrentIndex(std::max(0, m_layerSleeving->findData(layer.sleevingId)));
    m_layerFrom->clear();
    m_layerFrom->addItem(tr("End A (%1)").arg(nodeName(h, segment.nodeA)), false);
    m_layerFrom->addItem(tr("End B (%1)").arg(nodeName(h, segment.nodeB)), true);
    m_layerFrom->setCurrentIndex(layer.fromNodeB ? 1 : 0);
    auto lengthText = [&](std::optional<double> mm) { return mm ? formatLength(*mm, units, false) : QString(); };
    m_layerOffset->setText(layer.offsetMm != 0 ? formatLength(layer.offsetMm, units, false) : QString());
    m_layerLength->setText(lengthText(layer.lengthMm));
    m_layerUnder->setText(lengthText(layer.underMm));
    m_layerCut->setText(lengthText(layer.cutLengthMm));
    m_layerReason->setText(layer.cutLengthReason);

    QStringList notes;
    const calc::CoveredSpan span = calc::protectionSpan(layer, segment.lengthMm);
    if (segment.lengthMm > 0 && !calc::spanFits(span, segment.lengthMm))
        notes << tr("It does not fit within the segment's length.");
    if (const Sleeving *sleeving = library.sleeving(layer.sleevingId)) {
        const double under = layer.underMm.value_or(bundleMm);
        switch (calc::checkProtectionLayer(layer, *sleeving, bundleMm, h.settings.sleevingDiameterMarginPercent)) {
        case calc::SleevingFit::Fits:
            notes << tr("Fits over %1.").arg(formatLength(under, units));
            break;
        case calc::SleevingFit::TooSmall:
            notes << tr("Too small to go over %1.").arg(formatLength(under, units));
            break;
        case calc::SleevingFit::ShrinkTooLoose:
            notes << tr("Goes over %1 but will not shrink tight on it.").arg(formatLength(under, units));
            break;
        }
        if (!layer.underMm && row > 0)
            notes << tr("Checked against the bundle only: enter the measured diameter under it to "
                        "allow for the layers beneath.");
    }
    notes << tr("Cut length: %1.").arg(formatLength(calc::protectionCutLengthMm(layer, segment.lengthMm), units));
    m_layerFit->setText(notes.join(u' '));
}

void SegmentPanel::addLayer()
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    if (!current)
        return;
    LayoutSegment updated = *current;
    ProtectionLayer layer;
    layer.id = newId();
    updated.protectionLayers.push_back(layer);
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Add protection layer")));
    m_layers->setCurrentRow(m_layers->count() - 1);
    refresh();
    m_layerSleeving->setFocus();
}

void SegmentPanel::removeLayer()
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    const int row = m_layers->currentRow();
    if (!current || row < 0 || row >= int(current->protectionLayers.size()))
        return;
    LayoutSegment updated = *current;
    updated.protectionLayers.erase(updated.protectionLayers.begin() + row);
    m_document->undoStack()->push(
        new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Remove protection layer")));
}

void SegmentPanel::commitLayer()
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    const int row = m_layers->currentRow();
    if (!current || row < 0 || row >= int(current->protectionLayers.size()))
        return;
    const Units units = model->harness().info.units;
    LayoutSegment updated = *current;
    ProtectionLayer &layer = updated.protectionLayers[size_t(row)];
    // Empty: nullopt. A length that does not parse (or is negative) keeps the old value.
    auto readLength = [&](QLineEdit *edit, std::optional<double> &value) {
        const QString text = edit->text().trimmed();
        const QString shown = value ? formatLength(*value, units, false) : QString();
        if (text == shown)
            return;
        if (text.isEmpty()) {
            value.reset();
            return;
        }
        if (const auto mm = readTypedLength(edit, units))
            value = *mm;
    };
    layer.sleevingId = m_layerSleeving->currentData().toString();
    layer.fromNodeB = m_layerFrom->currentData().toBool();
    std::optional<double> offset = layer.offsetMm != 0 ? std::optional(layer.offsetMm) : std::nullopt;
    readLength(m_layerOffset, offset);
    layer.offsetMm = offset.value_or(0.0);
    readLength(m_layerLength, layer.lengthMm);
    readLength(m_layerUnder, layer.underMm);
    readLength(m_layerCut, layer.cutLengthMm);
    layer.cutLengthReason = m_layerReason->text().trimmed();
    if (updated != *current)
        m_document->undoStack()->push(
            new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Edit protection layer")));
    else
        refresh(); // put back text that did not parse
}

void SegmentPanel::commit()
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(m_id);
    if (!current)
        return;
    const Units units = model->harness().info.units;
    LayoutSegment updated = *current;
    updated.label = m_label->text();
    const QString text = m_length->text();
    const QString shown = current->lengthMm > 0 ? formatLength(current->lengthMm, units, false) : QString();
    if (text != shown) {
        const auto mm = text.trimmed().isEmpty() ? std::optional(0.0) : readTypedLength(m_length, units);
        if (!mm) {
            refresh();
            return;
        }
        updated.lengthMm = *mm;
    }
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Edit segment")));
}

// ---- LayoutNodePanel ------------------------------------------------------------------

LayoutNodePanel::LayoutNodePanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_ref(new QComboBox(this))
    , m_segments(new QLabel(this))
{
    m_ref->setToolTip(tr("What this point in the layout is: a connector, a splice, a wire end, or a "
                         "plain branch point."));
    auto *form = new QFormLayout(this);
    form->addRow(tr("Represents:"), m_ref);
    form->addRow(tr("Segments:"), m_segments);
    connect(m_ref, &QComboBox::activated, this, &LayoutNodePanel::commit);
    HarnessModel *model = document->model();
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this] {
            if (isVisible())
                refresh();
        });
}

void LayoutNodePanel::setNode(const QString &id)
{
    m_id = id;
    refresh();
}

void LayoutNodePanel::refresh()
{
    const Harness &h = m_document->model()->harness();
    const LayoutNode *node = m_document->model()->find<LayoutNode>(m_id);
    if (!node)
        return;
    QSet<QString> taken;
    for (const LayoutNode &n : h.layoutNodes) {
        if (n.id != m_id)
            taken.insert(n.refId);
        for (const QString &id : n.sharedRefIds)
            taken.insert(id);
    }
    const QSignalBlocker blocker(m_ref);
    m_ref->clear();
    m_ref->addItem(tr("Branch point (nothing)"), QString());
    for (const LayoutRef &ref : layoutRefs(h)) {
        if (!taken.contains(ref.refId))
            m_ref->addItem(ref.label, ref.refId);
    }
    m_ref->setCurrentIndex(std::max(0, m_ref->findData(node->refId)));
    int segments = 0;
    for (const LayoutSegment &s : h.layoutSegments)
        segments += (s.nodeA == m_id || s.nodeB == m_id) ? 1 : 0;
    m_segments->setText(QString::number(segments));
}

void LayoutNodePanel::commit()
{
    HarnessModel *model = m_document->model();
    const LayoutNode *current = model->find<LayoutNode>(m_id);
    if (!current)
        return;
    LayoutNode updated = *current;
    updated.refId = m_ref->currentData().toString();
    updated.type = LayoutNodeType::Branch;
    for (const LayoutRef &ref : layoutRefs(model->harness())) {
        if (ref.refId == updated.refId)
            updated.type = ref.nodeType;
    }
    if (updated.type == LayoutNodeType::Branch || updated.type == LayoutNodeType::Connector)
        updated.sharedRefIds.clear(); // only splice and free end points share their point
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutNode>(model, updated, tr("Edit layout node")));
}

// ---- AccessoryPanel ------------------------------------------------------------------

AccessoryPanel::AccessoryPanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_kind(new QComboBox(this))
    , m_text(new QLineEdit(this))
    , m_partNumber(new QLineEdit(this))
    , m_cover(new QComboBox(this))
    , m_coverLength(new QLineEdit(this))
    , m_coverUnits(new QLabel(this))
    , m_distance(new QLineEdit(this))
    , m_distanceUnits(new QLabel(this))
    , m_distanceNote(new QLabel(this))
    , m_notes(new CommitTextEdit(this))
    , m_labelFields(new QWidget(this))
{
    m_kind->addItem(tr("Label"), int(AccessoryKind::Label));
    m_kind->addItem(tr("Zip tie / strain relief"), int(AccessoryKind::Tie));
    m_kind->setAccessibleName(tr("Accessory kind"));
    m_text->setAccessibleName(tr("Label text"));
    m_text->setPlaceholderText(tr("what is printed, e.g. ECU or a logo"));
    m_partNumber->setAccessibleName(tr("Accessory part number"));
    m_partNumber->setPlaceholderText(tr("label stock or tie part number"));
    m_cover->setAccessibleName(tr("Label cover"));
    m_cover->setToolTip(tr("Protective cover over the label, e.g. clear heat shrink, from the sleeving "
                           "library. Its length is added to the sleeving totals in the BOM."));
    m_coverLength->setAccessibleName(tr("Cover length"));
    m_distance->setAccessibleName(tr("Distance along the segment"));
    m_distanceNote->setWordWrap(true);
    m_distanceNote->setEnabled(false);

    auto *coverLengthRow = new QHBoxLayout;
    coverLengthRow->addWidget(m_coverLength, 1);
    coverLengthRow->addWidget(m_coverUnits);
    auto *labelForm = new QFormLayout(m_labelFields);
    labelForm->setContentsMargins(0, 0, 0, 0);
    labelForm->addRow(tr("&Text:"), m_text);
    labelForm->addRow(tr("&Cover:"), m_cover);
    labelForm->addRow(tr("Cover length:"), coverLengthRow);

    auto *distanceRow = new QHBoxLayout;
    distanceRow->addWidget(m_distance, 1);
    distanceRow->addWidget(m_distanceUnits);
    auto *form = new QFormLayout;
    form->addRow(tr("&Kind:"), m_kind);
    form->addRow(tr("Part nu&mber:"), m_partNumber);
    form->addRow(m_labelFields);
    auto *distanceLabel = new QLabel(tr("&Distance:"), this);
    distanceLabel->setBuddy(m_distance);
    form->addRow(distanceLabel, distanceRow);
    form->addRow(m_distanceNote);
    form->addRow(tr("&Notes:"), m_notes);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch();

    for (QLineEdit *edit : {m_text, m_partNumber, m_coverLength, m_distance})
        connect(edit, &QLineEdit::editingFinished, this, &AccessoryPanel::commit);
    connect(m_kind, &QComboBox::activated, this, &AccessoryPanel::commit);
    connect(m_cover, &QComboBox::activated, this, &AccessoryPanel::commit);
    m_notes->onCommit = [this] { commit(); };
    HarnessModel *model = document->model();
    connect(model, &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &) {
        if (kind == EntityKind::LayoutAccessory || kind == EntityKind::LayoutSegment || kind == EntityKind::LayoutNode)
            refresh();
    });
    connect(model, &HarnessModel::libraryChanged, this, &AccessoryPanel::refresh);
    connect(model, &HarnessModel::infoChanged, this, &AccessoryPanel::refresh);
}

void AccessoryPanel::setAccessory(const QString &id)
{
    m_id = id;
    refresh();
}

void AccessoryPanel::refresh()
{
    HarnessModel *model = m_document->model();
    const LayoutAccessory *a = model->find<LayoutAccessory>(m_id);
    if (!a)
        return;
    const Harness &h = model->harness();
    const Units units = h.info.units;
    const QSignalBlocker b1(m_kind), b2(m_text), b3(m_partNumber), b4(m_cover), b5(m_coverLength), b6(m_distance);
    m_kind->setCurrentIndex(m_kind->findData(int(a->kind)));
    m_labelFields->setVisible(a->kind == AccessoryKind::Label);
    m_text->setText(a->text);
    m_partNumber->setText(a->partNumber);
    // Heat shrink first: the usual label cover.
    m_cover->clear();
    m_cover->addItem(tr("None"), QString());
    const Library &library = model->library();
    for (const bool shrink : {true, false}) {
        for (const Sleeving &s : library.sleevings) {
            if ((s.kind == SleevingKind::HeatShrink) == shrink)
                m_cover->addItem(QStringLiteral("%1 %2").arg(s.family, s.sizeLabel), s.id);
        }
    }
    if (!a->coverSleevingId.isEmpty() && m_cover->findData(a->coverSleevingId) < 0)
        m_cover->addItem(tr("%1 (not in library)").arg(a->coverSleevingId), a->coverSleevingId);
    m_cover->setCurrentIndex(m_cover->findData(a->coverSleevingId));
    m_coverLength->setText(a->coverLengthMm > 0 ? formatLength(a->coverLengthMm, units, false) : QString());
    m_coverLength->setEnabled(!a->coverSleevingId.isEmpty());
    m_coverUnits->setText(unitsSymbol(units));
    m_distanceUnits->setText(unitsSymbol(units));
    m_distance->setText(formatLength(a->offsetMm, units, false));
    const LayoutSegment *segment = model->find<LayoutSegment>(a->segmentId);
    const LayoutNode *from = segment ? model->find<LayoutNode>(segment->nodeA) : nullptr;
    QString fromName = from ? layoutRefLabel(h, from->refId) : QString();
    if (fromName.isEmpty())
        fromName = tr("the branch point");
    m_distanceNote->setText(segment && segment->lengthMm > 0
                                ? tr("From %1, along a segment %2 long.").arg(fromName, formatLength(segment->lengthMm, units))
                                : tr("From %1. Give the segment a length to place it by distance.").arg(fromName));
    m_distance->setEnabled(segment && segment->lengthMm > 0);
    m_notes->setTextIfDifferent(a->notes);
}

void AccessoryPanel::commit()
{
    HarnessModel *model = m_document->model();
    const LayoutAccessory *current = model->find<LayoutAccessory>(m_id);
    if (!current)
        return;
    const Units units = model->harness().info.units;
    LayoutAccessory updated = *current;
    updated.kind = AccessoryKind(m_kind->currentData().toInt());
    updated.text = m_text->text().trimmed();
    updated.partNumber = m_partNumber->text().trimmed();
    updated.coverSleevingId = updated.kind == AccessoryKind::Label ? m_cover->currentData().toString() : QString();
    if (updated.coverSleevingId.isEmpty()) {
        updated.coverLengthMm = 0;
    } else if (m_coverLength->text().trimmed().isEmpty()) {
        updated.coverLengthMm = 0;
    } else if (const auto length = readTypedLength(m_coverLength, units)) {
        updated.coverLengthMm = *length;
    }
    const LayoutSegment *segment = model->find<LayoutSegment>(updated.segmentId);
    // Not when unchanged: the shown text is rounded.
    if (segment && segment->lengthMm > 0 && m_distance->text() != formatLength(current->offsetMm, units, false)) {
        if (const auto distance = readTypedLength(m_distance, units)) {
            updated.offsetMm = std::min(*distance, segment->lengthMm);
            if (*distance > segment->lengthMm)
                showLengthHint(m_distance, tr("The segment is only %1 long: placed at its end.")
                                               .arg(formatLength(segment->lengthMm, units)));
        }
    }
    updated.notes = m_notes->toPlainText();
    if (updated != *current)
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(
            model, updated, updated.kind == AccessoryKind::Label ? tr("Edit label") : tr("Edit tie")));
    else
        refresh(); // undo invalid input
}

} // namespace tbh::app
