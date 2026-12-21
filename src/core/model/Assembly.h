// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

namespace tbh {

// #13 assemblies: a saved group of connectors (an ECU with its plugs), splices and free
// ends with their pins, circuit text and the wires between them. An assembly is a fragment
// (model/Fragment.h) kept in a .tbh file; its info.name and info.description name it.

// What an assembly holds, for the Insert Assembly list.
struct AssemblyContents
{
    int connectors = 0;
    int pins = 0;
    int splices = 0;
    int wires = 0;

    bool operator==(const AssemblyContents &) const = default;
};
AssemblyContents assemblyContents(const Harness &assembly);

// Readies an assembly for inserting into `target` (decision 6: a copy, never a link):
// every item gets a fresh id (so inserting into the drawing it was saved from copies too),
// and a connector or splice label already used in `target`, or earlier in the assembly,
// gets the next free number: "ECU" becomes "ECU-2", then "ECU-3" (D13-2). Free end labels
// (power and ground symbols such as "GND") are kept: several are normal.
void prepareAssembly(Harness &assembly, const Harness &target);

} // namespace tbh
