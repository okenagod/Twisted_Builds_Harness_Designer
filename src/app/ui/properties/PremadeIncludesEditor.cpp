// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/PremadeIncludesEditor.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QSignalBlocker>

namespace tbh::app {

PremadeIncludesEditor::PremadeIncludesEditor(QWidget *parent)
    : QWidget(parent)
{
    auto make = [this](const QString &text, const QString &name, const QString &tip) {
        auto *box = new QCheckBox(text, this);
        box->setAccessibleName(name);
        box->setToolTip(tip);
        connect(box, &QCheckBox::toggled, this, [this] { emit changed(); });
        return box;
    };
    m_housing = make(tr("&Housing"), tr("Housing"), tr("The connector housing comes with it"));
    m_seals = make(tr("S&eals"), tr("Seals"),
                   tr("The seals of the cavities with a crimped contact come with it, already fitted"));
    m_cavityPlugs = make(tr("Ca&vity plugs"), tr("Cavity plugs"), tr("The plugs of its empty cavities come with it"));
    m_accessories = make(tr("&Wedgelock, TPA, CPA and other accessories"), tr("Wedgelock, TPA, CPA and other accessories"),
                         tr("The housing's accessories from the parts library come with it"));
    m_bootBackshell = make(tr("&Boot / backshell"), tr("Boot / backshell"), tr("Its boot or backshell comes with it"));
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->addWidget(m_housing, 0, 0);
    grid->addWidget(m_seals, 0, 1);
    grid->addWidget(m_cavityPlugs, 0, 2);
    grid->addWidget(m_accessories, 1, 0, 1, 2);
    grid->addWidget(m_bootBackshell, 1, 2);
    setIncludes(PremadeIncludes{});
}

void PremadeIncludesEditor::setIncludes(const PremadeIncludes &includes)
{
    const QSignalBlocker block(this);
    m_housing->setChecked(includes.housing);
    m_seals->setChecked(includes.seals);
    m_cavityPlugs->setChecked(includes.cavityPlugs);
    m_accessories->setChecked(includes.accessories);
    m_bootBackshell->setChecked(includes.bootBackshell);
}

PremadeIncludes PremadeIncludesEditor::includes() const
{
    return PremadeIncludes{m_housing->isChecked(), m_seals->isChecked(), m_cavityPlugs->isChecked(),
                           m_accessories->isChecked(), m_bootBackshell->isChecked()};
}

} // namespace tbh::app
