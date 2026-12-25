// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/HarnessModel.h"

#include <QUndoCommand>

namespace tbh::app {

// Changes the harness name/description/revision/author/units.
class SetHarnessInfoCommand : public QUndoCommand
{
public:
    SetHarnessInfoCommand(HarnessModel *model, HarnessInfo newInfo, QUndoCommand *parent = nullptr);

    void redo() override;
    void undo() override;

private:
    HarnessModel *m_model;
    HarnessInfo m_old;
    HarnessInfo m_new;
};

// Changes the parts embedded in the harness (#13: parts an inserted assembly brings).
class SetEmbeddedLibraryCommand : public QUndoCommand
{
public:
    SetEmbeddedLibraryCommand(HarnessModel *model, Library newLibrary, QUndoCommand *parent = nullptr)
        : QUndoCommand(parent)
        , m_model(model)
        , m_old(model->harness().library)
        , m_new(std::move(newLibrary))
    {
    }
    void redo() override { m_model->setEmbeddedLibrary(m_new); }
    void undo() override { m_model->setEmbeddedLibrary(m_old); }

private:
    HarnessModel *m_model;
    Library m_old;
    Library m_new;
};

// Adds, changes or removes the photo under the layout (nullopt = none).
class SetPhotoCommand : public QUndoCommand
{
public:
    SetPhotoCommand(HarnessModel *model, std::optional<LayoutPhoto> newPhoto, const QString &text,
                    QUndoCommand *parent = nullptr)
        : QUndoCommand(text, parent)
        , m_model(model)
        , m_old(model->harness().photo)
        , m_new(std::move(newPhoto))
    {
    }
    void redo() override { m_model->setPhoto(m_new); }
    void undo() override { m_model->setPhoto(m_old); }

private:
    HarnessModel *m_model;
    std::optional<LayoutPhoto> m_old; // the image bytes are shared, not copied
    std::optional<LayoutPhoto> m_new;
};

// Changes harness settings (allowances, service loop, rounding, waste factors...).
class SetHarnessSettingsCommand : public QUndoCommand
{
public:
    SetHarnessSettingsCommand(HarnessModel *model, Settings newSettings, QUndoCommand *parent = nullptr);

    void redo() override;
    void undo() override;

private:
    HarnessModel *m_model;
    Settings m_old;
    Settings m_new;
};

// Replaces the schematic sheet list. Use the sheet builders in EditOps, which keep items
// on their sheets when the list changes.
class SetSheetsCommand : public QUndoCommand
{
public:
    SetSheetsCommand(HarnessModel *model, std::vector<SchematicSheet> newSheets, const QString &text,
                     QUndoCommand *parent = nullptr);

    void redo() override;
    void undo() override;

private:
    HarnessModel *m_model;
    std::vector<SchematicSheet> m_old;
    std::vector<SchematicSheet> m_new;
};

} // namespace tbh::app
