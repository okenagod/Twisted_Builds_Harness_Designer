// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QThread>

namespace tbh::io {

// Runs `attempt` until it returns true, up to 6 times with growing pauses (0.3 s in all).
// For opening, copying and replacing files: on Windows another program (a virus scanner, the
// search index, a sync client) may hold a file for a moment just after it was written, which
// makes these fail although nothing is wrong.
template <typename Attempt>
bool retryBriefly(Attempt attempt, bool wait = true)
{
    for (int pauseMs = 10;; pauseMs *= 2) {
        if (attempt())
            return true;
        if (pauseMs > 160)
            return false;
        if (wait)
            QThread::msleep(static_cast<unsigned long>(pauseMs));
    }
}

} // namespace tbh::io
