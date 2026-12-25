// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QSet>
#include <QStringList>
#include <QWidget>

#include <optional>

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace tbh {
struct LayoutSegment;
}

namespace tbh::app {

class CommitTextEdit;
class Document;

// One layout segment: entered length, label, and the wires routed through it.
class SegmentPanel : public QWidget
{
    Q_OBJECT

public:
    explicit SegmentPanel(Document *document, QWidget *parent = nullptr);
    void setSegment(const QString &id);
    void refresh();

private:
    void commit();

    Document *m_document;
    QString m_id;
    QLineEdit *m_length;
    QLabel *m_units;
    QLineEdit *m_label;
    QLabel *m_wireCount;
    QListWidget *m_wires;
    QLabel *m_bundle;
    QLabel *m_bundleNote;
    QComboBox *m_family;
    QComboBox *m_size;
    QLabel *m_fit;
    QLabel *m_recommendation;
    QPushButton *m_useRecommended;
    QCheckBox *m_addOnSleeving; // shown on factory-only segments
    // Measured on the photo; shown while the harness has one.
    QGroupBox *m_photo;
    QComboBox *m_reference;
    QLineEdit *m_photoExtra;
    QLabel *m_photoLength;
    QPushButton *m_usePhotoLength;
    void refreshPhoto(const LayoutSegment &segment);
    void commitPhoto();
    // Protection layers: a list (inside to outside) and the selected layer's fields.
    QListWidget *m_layers;
    QWidget *m_layerForm;
    QComboBox *m_layerSleeving;
    QComboBox *m_layerFrom;
    QLineEdit *m_layerOffset;
    QLineEdit *m_layerLength;
    QLineEdit *m_layerUnder;
    QLineEdit *m_layerCut;
    QLineEdit *m_layerReason;
    QLabel *m_layerFit;
    QPushButton *m_removeLayer;
    // Family the user picked (may differ from the assigned sleeving until a size is chosen).
    // nullopt: not picked, use the assigned sleeving's family or the first one; "": none.
    std::optional<QString> m_familyChoice;
    QString m_recommendedId;

    void assignSleeving(const QString &sleevingId);
    void refreshLayers(const LayoutSegment &segment, double bundleMm);
    void addLayer();
    void removeLayer();
    // Reads the selected layer's fields into the segment, as one undoable edit.
    void commitLayer();
};

// Several layout segments, e.g. the pieces of one branch split by splices: one sleeving for
// all of them (a single sleeve in the BOM where they meet at splices or bends). Recommends a
// size for the largest bundle among them. Extra layers stay per segment (SegmentPanel).
class SegmentsSleevingPanel : public QWidget
{
    Q_OBJECT

public:
    explicit SegmentsSleevingPanel(Document *document, QWidget *parent = nullptr);
    void setSegments(const QSet<QString> &ids);
    void refresh();

private:
    // Sets `sleevingId` (empty: none) on every segment, as one undoable edit.
    void assignSleeving(const QString &sleevingId);
    // Measures every segment with this reference; "" = none, kNearestReference = the nearest
    // one to each. Lengths typed for them stay (see useMeasuredLengths()).
    void assignReference(const QString &referenceId);
    void useMeasuredLengths();
    void refreshPhoto(const std::vector<const LayoutSegment *> &segments);

    Document *m_document;
    QStringList m_ids; // sorted, for a stable order
    QLabel *m_summary;
    QLabel *m_bundle;
    QComboBox *m_family;
    QComboBox *m_size;
    QLabel *m_mixed;
    QLabel *m_fit;
    QLabel *m_recommendation;
    QPushButton *m_useRecommended;
    QGroupBox *m_photo;
    QComboBox *m_reference;
    QLabel *m_photoState;
    QPushButton *m_useMeasured;
    std::optional<QString> m_familyChoice; // as SegmentPanel::m_familyChoice
    QString m_recommendedId;
};

// One layout node: what it stands for (connector, splice, wire end, or a branch point).
class LayoutNodePanel : public QWidget
{
    Q_OBJECT

public:
    explicit LayoutNodePanel(Document *document, QWidget *parent = nullptr);
    void setNode(const QString &id);
    void refresh();

private:
    void commit();

    Document *m_document;
    QString m_id;
    QComboBox *m_ref;
    QLabel *m_segments;
};

// One label or tie on the layout: text, part number, protective cover, where it sits.
class AccessoryPanel : public QWidget
{
    Q_OBJECT

public:
    explicit AccessoryPanel(Document *document, QWidget *parent = nullptr);
    void setAccessory(const QString &id);
    void refresh();

private:
    void commit();

    Document *m_document;
    QString m_id;
    QComboBox *m_kind;
    QLineEdit *m_text;
    QLineEdit *m_partNumber;
    QComboBox *m_cover;
    QLineEdit *m_coverLength;
    QLabel *m_coverUnits;
    QLineEdit *m_distance;
    QLabel *m_distanceUnits;
    QLabel *m_distanceNote;
    CommitTextEdit *m_notes;
    QWidget *m_labelFields; // text and cover rows, labels only
};

} // namespace tbh::app
