// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QWidget>

class QCheckBox;

namespace tbh::app {

// #16: the Included parts checklist of a pigtail (what comes with it besides its leads;
// contacts are per wire end). Used when saving a pre-made part and in a placed copy's
// connector Properties.
class PremadeIncludesEditor : public QWidget
{
    Q_OBJECT

public:
    explicit PremadeIncludesEditor(int columns, QWidget *parent = nullptr);

    void setIncludes(const PremadeIncludes &includes); // no changed() signal
    PremadeIncludes includes() const;

signals:
    void changed(); // by the user

private:
    QCheckBox *m_housing;
    QCheckBox *m_seals;
    QCheckBox *m_cavityPlugs;
    QCheckBox *m_accessories;
    QCheckBox *m_bootBackshell;
};

} // namespace tbh::app
