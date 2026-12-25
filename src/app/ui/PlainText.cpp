// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PlainText.h"

#include <QCoreApplication>
#include <QEvent>
#include <QLabel>

namespace tbh::app {

namespace {

void makePlain(QLabel *label)
{
    if (label->textFormat() == Qt::AutoText)
        label->setTextFormat(Qt::PlainText);
}

class PlainTextFilter : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // Sent once to each widget, before it is first shown or laid out. A tooltip's label
        // gets it before its text is set. A window's labels are done with the window: laying
        // it out asks for their size, which already reads the text.
        if (event->type() == QEvent::Polish && watched->isWidgetType()) {
            if (auto *label = qobject_cast<QLabel *>(watched))
                makePlain(label);
            if (static_cast<QWidget *>(watched)->isWindow()) {
                for (QLabel *label : watched->findChildren<QLabel *>())
                    makePlain(label);
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

} // namespace

void installPlainText(QCoreApplication &app)
{
    app.installEventFilter(new PlainTextFilter(&app));
}

} // namespace tbh::app
