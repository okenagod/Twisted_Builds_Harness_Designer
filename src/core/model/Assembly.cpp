// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/Assembly.h"

#include "model/Fragment.h"

#include <QSet>

namespace tbh {

AssemblyContents assemblyContents(const Harness &assembly)
{
    AssemblyContents contents;
    contents.connectors = int(assembly.connectors.size());
    for (const Connector &c : assembly.connectors)
        contents.pins += int(c.pins.size());
    contents.splices = int(assembly.splices.size());
    contents.wires = int(assembly.wires.size());
    return contents;
}

namespace {

// `label`, or with the next free "-n" if it is taken; the result is marked taken.
QString freeLabel(const QString &label, QSet<QString> &used)
{
    if (label.isEmpty())
        return label;
    QString result = label;
    for (int n = 2; used.contains(result); ++n)
        result = label + u'-' + QString::number(n);
    used.insert(result);
    return result;
}

} // namespace

void prepareAssembly(Harness &assembly, const Harness &target)
{
    assignNewIds(assembly);
    QSet<QString> connectorLabels;
    for (const Connector &c : target.connectors)
        connectorLabels.insert(c.label);
    for (Connector &c : assembly.connectors)
        c.label = freeLabel(c.label, connectorLabels);
    QSet<QString> spliceLabels;
    for (const Splice &s : target.splices)
        spliceLabels.insert(s.label);
    for (Splice &s : assembly.splices)
        s.label = freeLabel(s.label, spliceLabels);
}

} // namespace tbh
