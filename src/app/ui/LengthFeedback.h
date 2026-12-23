// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QLineEdit>
#include <QString>

#include <optional>

namespace tbh::app {

// Says so under the field when what was typed in it is not a length: the field goes back to
// the stored value, which would otherwise look as if the typing was ignored.
void showLengthHint(QLineEdit *field, const QString &message);

// Reads a length typed in `field` (parseLength()). Text that is not one, or is below
// `minimumMm`, is pointed out under the field and gives nullopt.
std::optional<double> readTypedLength(QLineEdit *field, Units units, double minimumMm = 0);

} // namespace tbh::app
