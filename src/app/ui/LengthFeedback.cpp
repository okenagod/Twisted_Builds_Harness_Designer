// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LengthFeedback.h"

#include "ui/Format.h"

#include <QToolTip>

namespace tbh::app {

void showLengthHint(QLineEdit *field, const QString &message)
{
    constexpr int kShownMs = 6000;
    if (field->isVisible())
        QToolTip::showText(field->mapToGlobal(QPoint(0, field->height())), message, field, {}, kShownMs);
}

std::optional<double> readTypedLength(QLineEdit *field, Units units, double minimumMm)
{
    const std::optional<double> mm = parseLength(field->text(), units);
    if (mm && *mm >= minimumMm) {
        QToolTip::hideText(); // from an earlier try
        return mm;
    }
    showLengthHint(field, notALengthText(field->text().trimmed(), units));
    return std::nullopt;
}

} // namespace tbh::app
