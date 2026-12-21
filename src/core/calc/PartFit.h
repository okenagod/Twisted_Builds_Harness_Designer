// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Whether a wire suits a terminal or seal from the connector parts library.

#include "model/Harness.h"

namespace tbh::calc {

// Conductor cross-section in mm2. AWG n: diameter 0.127 mm * 92^((36 - n) / 39), area
// pi * d^2 / 4. mm2 is the value itself.
double gaugeAreaMm2(const Gauge &gauge);

// Unknown: the part gives no range. TooSmall / TooLarge: the wire is below / above it.
// Bounds allow 2 % for rounding in datasheets (e.g. 0.5 mm2 against 20 AWG = 0.518 mm2).
enum class Fit { Unknown, Fits, TooSmall, TooLarge };

// Conductor size against the part's rating. Each unit is checked against the rating in that
// unit, as datasheets give them (e.g. 0460-202-16141: "16-20 AWG (0.5-1.5 mm2)"):
// - an AWG wire against wireMin / wireMax when they are AWG, by cross-section;
// - a mm2 wire against wireMinMm2 / wireMaxMm2, or wireMin / wireMax when they are mm2.
// When the part is rated in the other unit only, the wire (AWG rating) or the bounds (mm2
// rating) are taken at their standard equivalent: the nearest even AWG by cross-section
// (standardAwg()), which gives the usual ISO 6722 / SAE J1128 pairs 0.5 = 20, 0.75 and
// 1.0 = 18, 1.5 = 16, 2.5 = 14, 4 = 12 AWG. So 1.5 mm2 fits a 20-16 AWG contact and 2.5 mm2
// does not. A missing bound does not limit that side.
Fit wireSizeFit(const PinPart &part, const Gauge &gauge);
// Several wires in one terminal: their total cross-section (mm2) against the rating in the
// wires' unit (`wiresSystem`), or the other one strictly by cross-section when it is the
// only one.
Fit wireTotalFit(const PinPart &part, double totalMm2, GaugeSystem wiresSystem);
// The even AWG whose cross-section is nearest to `mm2` (by ratio), e.g. 1.5 -> 16.
int standardAwg(double mm2);
// Insulation outer diameter against insulationMinMm / insulationMaxMm.
Fit insulationFit(const PinPart &part, double outerDiameterMm);

// A boot opening over a bundle of `bundleMm`: TooSmall when the bundle is larger than the
// expanded diameter (it does not go on), TooLarge when the recovered diameter is larger than
// the bundle (it does not grip when shrunk). Same 2 % allowance; Unknown without diameters.
Fit bootOpeningFit(const BootOpening &opening, double bundleMm);

struct Problem;

// Problems with library parts, using the library's part data (parts it lacks are not checked):
// - a terminal whose wire size range does not take the conductor on it (several wires in one
//   terminal count by their total cross-section);
// - a terminal or seal whose insulation range does not take a wire's outer diameter (from
//   the wire's wire type; single-wire cavities only);
// - a terminal, seal or plug the connector's library housing does not list;
// - a terminal, seal or plug whose contact size differs from its cavity's size
//   (ConnectorPart::cavitySizes);
// - a free end terminal (ring, eyelet) that does not take its wire's size;
// - a connector's boot that its library entry does not list for the connector's housing,
//   or whose last (wire end) opening does not fit the bundle of the connector's wires
//   (straight and angled boots).
// Kind PartMismatch, one per finding, appended to `problems`.
void addPartProblems(const Harness &harness, const Library &library, std::vector<Problem> &problems);

} // namespace tbh::calc
