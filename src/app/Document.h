// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PartWarnings.h"
#include "model/HarnessModel.h"

#include <QObject>
#include <QUndoStack>

namespace tbh::app {

// Style given to newly drawn wires: the last style the user picked this session.
struct WireStyle {
    QString baseColor = QStringLiteral("BLK");
    QString stripeColor;
    Gauge gauge{18, GaugeSystem::Awg};
    QString wireTypeId;
};

// One open harness: model, undo history and file path. Modified state is the
// undo stack's clean state, "recovered and not yet saved", or cut marks changed since the
// last save (they are not on the undo stack).
class Document : public QObject
{
    Q_OBJECT

public:
    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    HarnessModel *model() { return &m_model; }
    QUndoStack *undoStack() { return &m_undoStack; }
    // Library part misfits of the harness, by pin and free end.
    PartWarnings *partWarnings() { return &m_partWarnings; }

    QString filePath() const { return m_filePath; }
    // True if the file no longer holds what was last opened from or saved to it (another
    // program wrote it). False when it is gone or was recovered: nothing to compare.
    bool changedOnDisk() const;
    bool isModified() const { return !m_undoStack.isClean() || m_recovered || m_cutMarksChanged; }

    void newHarness();
    bool open(const QString &path, QString *error);
    bool saveAs(const QString &path, QString *error);
    // Opens an autosaved recovery file. The document takes `originalPath` (empty for a
    // never-saved harness) and stays modified until it is saved.
    bool openRecovered(const QString &recoveryPath, const QString &originalPath, QString *error);
    // Writes the current harness (with its library entries embedded) to `path` without
    // changing the document's path or modified state. Used by save and autosave.
    bool writeCopy(const QString &path, QString *error) const;

    const WireStyle &wireStyle() const { return m_wireStyle; }
    void setWireStyle(const WireStyle &style) { m_wireStyle = style; }

signals:
    void filePathChanged();
    void modifiedChanged(bool modified);

private:
    void setFilePath(const QString &path);
    void setRecovered(bool recovered);
    void setCutMarksChanged(bool changed);
    // Sets one of the flags isModified() reads and emits modifiedChanged if that changes it.
    void setFlag(bool &flag, bool value);

    HarnessModel m_model;
    PartWarnings m_partWarnings{&m_model};
    QUndoStack m_undoStack;
    QString m_filePath;
    QByteArray m_fileHash; // of the file when it was opened or saved; empty = not known
    WireStyle m_wireStyle;
    bool m_recovered = false;
    bool m_cutMarksChanged = false;
};

} // namespace tbh::app
