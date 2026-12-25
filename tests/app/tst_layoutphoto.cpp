// SPDX-License-Identifier: GPL-3.0-or-later
// Measuring segment lengths on a photo under the layout.
#include "Autosave.h"
#include "CanvasTestHelpers.h"
#include "Document.h"
#include "SelectionModel.h"
#include "Translations.h"
#include "calc/PhotoMeasure.h"
#include "calc/WireLength.h"
#include "commands/EntityCommands.h"
#include "commands/EditOps.h"
#include "io/HarnessJson.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutView.h"
#include "layout/PhotoImport.h"
#include "ui/MainWindow.h"
#include "ui/theme/Theme.h"
#include "ui/properties/LayoutPanels.h"

#include <QBuffer>
#include <QComboBox>
#include <QDir>
#include <QImage>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {

/* A 1600 x 800 photo drawn 1:1 from (0, 0), with one reference of 200 units for 100 mm:
   0.5 mm per unit. J1 (n1) at (200, 200), J2 (n2) at (1000, 200), J3 (n3) at (600, 700).  */
Harness sample()
{
    Harness h;
    h.info.units = Units::Millimeters;
    for (int i = 1; i <= 3; ++i) {
        Connector c;
        c.id = u"c%1"_s.arg(i);
        c.label = u"J%1"_s.arg(i);
        Pin pin;
        pin.id = c.id + u"p1"_s;
        pin.label = u"1"_s;
        c.pins = {pin};
        h.connectors.push_back(c);
    }
    h.layoutNodes = {LayoutNode{u"n1"_s, LayoutNodeType::Connector, u"c1"_s, QPointF(200, 200), {}, {}},
                     LayoutNode{u"n2"_s, LayoutNodeType::Connector, u"c2"_s, QPointF(1000, 200), {}, {}},
                     LayoutNode{u"n3"_s, LayoutNodeType::Connector, u"c3"_s, QPointF(600, 700), {}, {}}};
    Wire w;
    w.id = u"w1"_s;
    w.endA = PinRef{u"c1"_s, u"c1p1"_s};
    w.endB = PinRef{u"c2"_s, u"c2p1"_s};
    w.baseColor = u"RED"_s;
    h.wires = {w};
    QImage image(1600, 800, QImage::Format_RGB32);
    image.fill(QColor(90, 110, 90));
    QPainter p(&image);
    p.fillRect(100, 100, 700, 400, QColor(60, 60, 70));
    p.end();
    LayoutPhoto photo;
    QBuffer buffer(&photo.jpeg);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPG");
    photo.size = QSizeF(1600, 800);
    photo.references = {PhotoReference{u"r1"_s, u"Reference 1"_s, QPointF(100, 600), QPointF(300, 600), 100, {}}};
    h.photo = photo;
    return h;
}

struct Bench
{
    explicit Bench(const Harness &h = sample())
        : view(&document, &selection)
    {
        document.model()->reset(h);
        view.resize(1000, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.zoomToFit();
        QCoreApplication::processEvents();
    }
    QPoint at(const QPointF &scene) const { return view.mapFromScene(scene); }
    void click(const QPointF &scene) { QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(scene)); }
    void drag(const QPointF &from, const QPointF &to)
    {
        QTest::mousePress(view.viewport(), Qt::LeftButton, {}, at(from));
        QTest::mouseMove(view.viewport(), at((from + to) / 2));
        QTest::mouseMove(view.viewport(), at(to));
        QTest::mouseRelease(view.viewport(), Qt::LeftButton, {}, at(to));
    }
    void type(const QString &text)
    {
        QLineEdit *editor = nullptr;
        for (auto *e : view.viewport()->findChildren<QLineEdit *>())
            editor = e->isVisible() ? e : editor;
        QVERIFY(editor);
        editor->setText(text);
        QTest::keyClick(editor, Qt::Key_Return);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    const Harness &h() { return document.model()->harness(); }
    const LayoutSegment &segment(size_t i = 0) { return h().layoutSegments.at(i); }

    Document document;
    SelectionModel selection{document.model()};
    LayoutView view;
};

// Lengths read back from clicks: a pixel is up to 2.5 units here, about a millimeter.
bool near(double a, double b, double tolerance = 4)
{
    return qAbs(a - b) <= tolerance;
}

void verifyLoadable(const Harness &h)
{
    QString error;
    QVERIFY2(io::deserializeHarness(io::serializeHarness(h), &error), qPrintable(error));
}

} // namespace

class TestLayoutPhoto : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_layoutphoto"_s);
        QSettings().clear();
        QDir(Autosave::recoveryDirectory()).removeRecursively();
        installTranslators(*qApp, u"en"_s);
    }

    void importsUprightWithoutMetadata()
    {
        // A 40 x 20 JPEG, red left and blue right, marked "rotate 90 degrees clockwise" and
        // carrying a comment. Upright it is 20 x 40 with red on top.
        QImage image(40, 20, QImage::Format_RGB32);
        image.fill(Qt::red);
        QPainter p(&image);
        p.fillRect(20, 0, 20, 20, Qt::blue);
        p.end();
        image.setText(u"Description"_s, u"SECRET-PLACE"_s);
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buffer, "JPG", 100));
        QVERIFY(jpeg.contains("SECRET-PLACE"));
        // EXIF APP1 right after SOI: big-endian TIFF, one tag, Orientation (0x0112) = 6.
        const QByteArray exif = QByteArray::fromHex("ffe10022457869660000"
                                                    "4d4d002a00000008"
                                                    "0001"
                                                    "011200030000000100060000"
                                                    "00000000");
        jpeg.insert(2, exif);
        QTemporaryDir dir;
        QFile file(dir.filePath(u"a.jpg"_s));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(jpeg);
        file.close();

        QString error;
        const auto imported = importPhoto(file.fileName(), &error);
        QVERIFY2(imported, qPrintable(error));
        QVERIFY(!imported->contains("SECRET-PLACE"));
        QVERIFY(!imported->contains("Exif"));
        const QImage upright = decodePhoto(*imported);
        QCOMPARE(upright.size(), QSize(20, 40));
        QVERIFY(upright.pixelColor(10, 5).red() > 200);
        QVERIFY(upright.pixelColor(10, 35).blue() > 200);

        const auto photo = makeLayoutPhoto(*imported, QPointF(100, 100));
        QVERIFY(photo);
        QCOMPARE(photo->size, QSizeF(450, 900)); // 900 on the longer side
        QCOMPARE(photo->position, QPointF(-125, -350));
    }

    void importScalesDownAndRefusesOtherFiles()
    {
        QTemporaryDir dir;
        const QString big = dir.filePath(u"big.png"_s);
        QImage image(5000, 1000, QImage::Format_RGB32);
        image.fill(Qt::gray);
        QVERIFY(image.save(big));
        QCOMPARE(decodePhoto(importPhoto(big, nullptr).value()).size(), QSize(4000, 800));
        QFile text(dir.filePath(u"text.jpg"_s));
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("hello");
        text.close();
        QString error;
        QVERIFY(!importPhoto(text.fileName(), &error));
        QVERIFY(error.contains(u"text.jpg"_s));
        // A file from someone else: nothing larger than an import writes is decoded.
        QByteArray huge;
        QBuffer buffer(&huge);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buffer, "JPG"));
        QVERIFY(decodePhoto(huge).isNull());
        QVERIFY(decodePhoto("rubbish").isNull());
    }

    void addsReplacesAndRemovesThePhoto()
    {
        Harness h = sample();
        h.photo.reset();
        Bench b(h);
        QTemporaryDir dir;
        auto file = [&](int width, int height) {
            QImage image(width, height, QImage::Format_RGB32);
            image.fill(Qt::darkGreen);
            const QString path = dir.filePath(u"%1x%2.png"_s.arg(width).arg(height));
            image.save(path);
            return path;
        };
        QString error;
        QVERIFY(b.view.setPhoto(file(400, 200), &error));
        QVERIFY(b.h().photo);
        QVERIFY(b.view.layoutScene()->isPhotoVisible());
        QVERIFY(!b.view.layoutScene()->snapToGrid());
        b.document.undoStack()->undo();
        QVERIFY(!b.h().photo);
        QVERIFY(b.view.layoutScene()->snapToGrid());
        b.document.model()->reset(sample());
        const QString id = b.view.drawRoute(u"n1"_s, u"n2"_s, {});
        QCOMPARE(b.segment().lengthMm, 400.0); // 800 units * 0.5

        // The same proportions (2:1): references and measured lengths stay.
        QVERIFY(b.view.setPhoto(file(800, 400), &error));
        QCOMPARE(b.h().photo->references.size(), size_t(1));
        QCOMPARE(b.segment().photoReferenceId, u"r1"_s);
        // Another picture: they go, the length stays as entered.
        QVERIFY(b.view.setPhoto(file(300, 300), &error));
        QVERIFY(b.h().photo->references.empty());
        QVERIFY(b.segment().photoReferenceId.isEmpty());
        QCOMPARE(b.segment().lengthMm, 400.0);
        b.document.undoStack()->undo();
        QCOMPARE(b.segment().photoReferenceId, u"r1"_s);

        b.view.removePhoto();
        QVERIFY(!b.h().photo);
        QCOMPARE(b.segment().lengthMm, 400.0);
        QVERIFY(b.segment().photoReferenceId.isEmpty());
        QVERIFY(calc::findProblems(b.h(), b.h().library).size() < 3);
        b.document.undoStack()->undo();
        QVERIFY(b.h().photo);
        QCOMPARE(b.segment().id, id);
        verifyLoadable(b.h());
    }

    void drawsAReference()
    {
        Bench b;
        b.view.setTool(LayoutView::Tool::Reference);
        b.drag(QPointF(1200, 100), QPointF(1200, 500));
        QCOMPARE(b.h().photo->references.size(), size_t(1)); // not before it has a length
        b.type(u"300"_s);
        QCOMPARE(b.h().photo->references.size(), size_t(2));
        const PhotoReference &r = b.h().photo->references[1];
        QCOMPARE(r.name, u"Reference 2"_s);
        QCOMPARE(r.lengthMm, 300.0);
        QVERIFY(near(QLineF(r.a, r.b).length(), 400, 6));
        // Nothing typed, or not a length: no reference.
        b.drag(QPointF(1300, 100), QPointF(1300, 500));
        b.type({});
        b.drag(QPointF(1300, 100), QPointF(1300, 500));
        b.type(u"abc"_s);
        b.click(QPointF(1300, 300)); // a click is not a line
        QCOMPARE(b.h().photo->references.size(), size_t(2));
        b.document.undoStack()->undo();
        QCOMPARE(b.h().photo->references.size(), size_t(1));
    }

    void routesByClicking()
    {
        Bench b;
        QSignalSpy status(&b.view, &LayoutView::statusMessage);
        b.view.setTool(LayoutView::Tool::Route);
        b.click(QPointF(500, 400)); // not on a point
        QCOMPARE(status.size(), 1);
        QVERIFY(b.h().layoutSegments.empty());
        // J1 (200,200) - (200,400) - (1000,400) - J2 (1000,200): 200 + 800 + 200 = 1200
        // units * 0.5 = 600 mm.
        b.click(QPointF(200, 200));
        b.click(QPointF(200, 400));
        b.click(QPointF(700, 100)); // a mistake, taken back
        QTest::keyClick(&b.view, Qt::Key_Backspace);
        b.click(QPointF(1000, 400));
        b.click(QPointF(1000, 200));
        QCOMPARE(b.h().layoutSegments.size(), size_t(1));
        QCOMPARE(b.segment().via.size(), size_t(2));
        QVERIFY2(near(b.segment().lengthMm, 600), qPrintable(QString::number(b.segment().lengthMm)));
        QCOMPARE(b.segment().photoReferenceId, u"r1"_s);
        QCOMPARE(b.document.undoStack()->count(), 1);
        // The wire is routed through it.
        QCOMPARE(calc::wiresBySegment(b.h(), calc::LayoutGraph(b.h())).value(b.segment().id).size(), size_t(1));

        // A branch from J3 onto the middle of the bundle at (600, 400): 300 units = 150 mm.
        // The bundle is split there into 600 units each side, 300 mm.
        b.click(QPointF(600, 700));
        b.click(QPointF(600, 400));
        QCOMPARE(b.h().layoutSegments.size(), size_t(3));
        QCOMPARE(b.h().layoutNodes.size(), size_t(4));
        QVERIFY(near(b.segment(0).lengthMm, 300));
        QVERIFY(near(b.segment(1).lengthMm, 300));
        QVERIFY(near(b.segment(2).lengthMm, 150));
        QCOMPARE(b.segment(0).via.size(), size_t(1));
        QCOMPARE(b.segment(1).via.size(), size_t(1));
        for (const LayoutSegment &s : b.h().layoutSegments)
            QVERIFY(calc::followsPhoto(b.h(), s));
        verifyLoadable(b.h());
        b.document.undoStack()->undo();
        QCOMPARE(b.h().layoutSegments.size(), size_t(1));
        QCOMPARE(b.h().layoutNodes.size(), size_t(3));

        // Esc gives up; a double-click ends in empty space with a branch point.
        b.click(QPointF(600, 700));
        b.click(QPointF(500, 600));
        QTest::keyClick(&b.view, Qt::Key_Escape);
        QCOMPARE(b.h().layoutSegments.size(), size_t(1));
        b.click(QPointF(600, 700));
        b.click(QPointF(1200, 700));
        QTest::mouseDClick(b.view.viewport(), Qt::LeftButton, {}, b.at(QPointF(1200, 700)));
        QCOMPARE(b.h().layoutSegments.size(), size_t(2));
        QCOMPARE(b.h().layoutNodes.size(), size_t(4));
        QVERIFY(near(b.segment(1).lengthMm, 300)); // 600 units
    }

    void needsAPhotoAndAReference()
    {
        Harness h = sample();
        h.photo->references.clear();
        Bench b(h);
        b.view.setTool(LayoutView::Tool::Route);
        b.click(QPointF(200, 200));
        b.click(QPointF(1000, 200));
        QVERIFY(b.h().layoutSegments.empty());
        QVERIFY(b.view.drawRoute(u"n1"_s, u"n2"_s, {}).isEmpty());
        QCOMPARE(b.document.undoStack()->count(), 0);
    }

    void measuresTheSegmentAlreadyThere()
    {
        Harness h = sample();
        LayoutSegment s;
        s.id = u"s1"_s;
        s.nodeA = u"n2"_s; // the other way round than the route is drawn
        s.nodeB = u"n1"_s;
        s.lengthMm = 77;
        s.label = u"Trunk"_s;
        s.photoExtraMm = 10;
        h.layoutSegments = {s};
        Bench b(h);
        const std::vector<QPointF> via{QPointF(200, 400), QPointF(1000, 400)};
        QCOMPARE(b.view.drawRoute(u"n1"_s, u"n2"_s, via), u"s1"_s);
        QCOMPARE(b.h().layoutSegments.size(), size_t(1));
        QCOMPARE(b.segment().label, u"Trunk"_s);
        QCOMPARE(b.segment().via, (std::vector<QPointF>{via[1], via[0]}));
        QCOMPARE(b.segment().lengthMm, 610.0); // 1200 * 0.5 + 10
    }

    void lengthsFollowTheDrawingUntilTyped()
    {
        Bench b;
        b.view.drawRoute(u"n1"_s, u"n2"_s, {QPointF(200, 400), QPointF(1000, 400)});
        QUndoStack *stack = b.document.undoStack();
        QCOMPARE(b.segment().lengthMm, 600.0);

        // J2 (held by its body, above its point) 192 units down, to (1000, 392): 1008 units,
        // 504 mm. One undo step.
        const int steps = stack->count();
        b.selection.setSelection({});
        b.drag(QPointF(1000, 190), QPointF(1000, 382));
        QVERIFY2(near(b.segment().lengthMm, 504), qPrintable(QString::number(b.segment().lengthMm)));
        QCOMPARE(stack->count(), steps + 1);
        stack->undo();
        QCOMPARE(b.segment().lengthMm, 600.0);
        QCOMPARE(b.h().layoutNodes[1].position, QPointF(1000, 200));

        // A route point: (200,400) to (200,600) makes it 400 + sqrt(800^2+200^2) + 200 =
        // 1424.6 units, 712 mm.
        Selection s;
        s.layoutSegments.insert(b.segment().id);
        b.selection.setSelection(s);
        b.drag(QPointF(200, 400), QPointF(200, 600));
        QVERIFY2(near(b.segment().lengthMm, 712), qPrintable(QString::number(b.segment().lengthMm)));
        stack->undo();

        // The reference is really 200 mm: twice as long.
        b.view.editReferenceLength(u"r1"_s);
        b.type(u"200"_s);
        QCOMPARE(b.segment().lengthMm, 1200.0);
        stack->undo();
        QCOMPARE(b.segment().lengthMm, 600.0);

        // Its end dragged from 200 to 400 units long: half the scale.
        b.selection.setSelection({});
        b.drag(QPointF(300, 600), QPointF(500, 600));
        QVERIFY2(near(b.segment().lengthMm, 300), qPrintable(QString::number(b.segment().lengthMm)));
        stack->undo();

        // Typed over: nothing changes it any more.
        b.view.editSegmentLength(b.segment().id);
        b.type(u"555"_s);
        QCOMPARE(b.segment().lengthMm, 555.0);
        b.drag(QPointF(1000, 190), QPointF(1000, 290));
        QCOMPARE(b.segment().lengthMm, 555.0);
        // A deleted reference leaves the lengths, too.
        b.view.deleteReference(u"r1"_s);
        QCOMPARE(b.segment().lengthMm, 555.0);
        verifyLoadable(b.h());
    }

    void routeMovesWithBothItsEnds()
    {
        Bench b;
        b.view.drawRoute(u"n1"_s, u"n2"_s, {QPointF(600, 400)});
        const double before = b.segment().lengthMm;
        Selection s;
        s.layoutNodes = {u"n1"_s, u"n2"_s};
        b.selection.setSelection(s);
        QTest::keyClick(&b.view, Qt::Key_Down);
        const double dy = b.h().layoutNodes[0].position.y() - 200;
        QVERIFY(dy > 0);
        QCOMPARE(b.segment().via, (std::vector<QPointF>{QPointF(600, 400 + dy)}));
        QCOMPARE(b.segment().lengthMm, before);
    }

    void routePointsFromTheMenu()
    {
        Bench b;
        b.view.drawRoute(u"n1"_s, u"n2"_s, {});
        canvastest::contextMenuAt(b.view, b.at(QPointF(400, 200)), u"Add Route Point Here"_s);
        QCOMPARE(b.segment().via.size(), size_t(1));
        const QStringList texts =
            canvastest::contextMenuAt(b.view, b.at(b.segment().via[0]), u"Remove Route Point"_s);
        QVERIFY(texts.contains(u"Remove Route Point"_s));
        QVERIFY(b.segment().via.empty());
        QCOMPARE(b.segment().lengthMm, 400.0);
        // The reference's own menu.
        canvastest::contextMenuAt(b.view, b.at(QPointF(200, 600)), u"Delete Reference"_s);
        QVERIFY(b.h().photo->references.empty());
    }

    void panelPicksTheReferenceAndHiddenPart()
    {
        Harness h = sample();
        h.photo->references.push_back(
            PhotoReference{u"r2"_s, u"Reference 2"_s, QPointF(1400, 100), QPointF(1500, 100), 100, {}});
        LayoutSegment s;
        s.id = u"s1"_s;
        s.nodeA = u"n1"_s;
        s.nodeB = u"n2"_s;
        s.lengthMm = 77;
        h.layoutSegments = {s};
        Document document;
        document.model()->reset(h);
        SegmentPanel panel(&document);
        panel.setSegment(u"s1"_s);
        panel.show();
        auto named = [&](const QString &name) {
            for (QWidget *w : panel.findChildren<QWidget *>()) {
                if (w->accessibleName() == name)
                    return w;
            }
            return static_cast<QWidget *>(nullptr);
        };
        auto *reference = qobject_cast<QComboBox *>(named(u"Photo reference"_s));
        auto *extra = qobject_cast<QLineEdit *>(named(u"Length not visible on the photo"_s));
        QVERIFY(reference && extra);
        QCOMPARE(reference->count(), 3);
        QVERIFY(!extra->isEnabled());
        const auto &segments = document.model()->harness().layoutSegments;
        reference->setCurrentIndex(2);
        emit reference->activated(2);
        QCOMPARE(segments[0].lengthMm, 800.0); // 800 units at 1 mm
        extra->setText(u"30"_s);
        emit extra->editingFinished();
        QCOMPARE(segments[0].lengthMm, 830.0);
        reference->setCurrentIndex(0); // not measured: the length stays
        emit reference->activated(0);
        QCOMPARE(segments[0].lengthMm, 830.0);
        QCOMPARE(segments[0].photoExtraMm, 0.0);
    }

    void splitsAMeasuredSegmentWhereItIsDrawn()
    {
        Bench b;
        const QString id = b.view.drawRoute(u"n1"_s, u"n2"_s, {QPointF(200, 400), QPointF(1000, 400)});
        LayoutNode node{u"x"_s, LayoutNodeType::Branch, {}, QPointF(200, 400), {}, {}};
        HarnessModel *model = b.document.model();
        // At a quarter of 1200 units: (300, 400), 150 mm and 450 mm.
        node.position = QPointF(300, 400);
        b.document.undoStack()->push(new AddEntityCommand<LayoutNode>(model, node, {}, {}));
        b.document.undoStack()->push(splitSegmentAt(model, id, u"x"_s, 0.25, {}, {}).release());
        QCOMPARE(b.segment(0).lengthMm, 150.0);
        QCOMPARE(b.segment(1).lengthMm, 450.0);
        QCOMPARE(calc::measuredLengthMm(b.h(), b.segment(0)), std::optional(150.0));
        QCOMPARE(calc::measuredLengthMm(b.h(), b.segment(1)), std::optional(450.0));
    }

    void oneReferenceForManySegments()
    {
        // 0.5 mm per unit with r1. n1-n2: 800 units = 400 mm. n1-n3: 400 x 500 units, 640.3 =
        // 320 mm. r2 lies by n3-n2 (640.3 units too) and is 1 mm per unit: 640 mm.
        Harness h = sample();
        h.photo->references.push_back(PhotoReference{u"r2"_s, u"Reference 2"_s, {850, 450}, {950, 450}, 100, {}});
        auto add = [&](const QString &id, const QString &a, const QString &b, double mm) {
            LayoutSegment s;
            s.id = id;
            s.nodeA = a;
            s.nodeB = b;
            s.lengthMm = mm;
            h.layoutSegments.push_back(s);
        };
        add(u"s1"_s, u"n1"_s, u"n2"_s, 0);
        add(u"s2"_s, u"n1"_s, u"n3"_s, 55); // typed
        add(u"s3"_s, u"n3"_s, u"n2"_s, 0);
        Bench b(h);
        SegmentsSleevingPanel panel(&b.document);
        panel.setSegments({u"s1"_s, u"s2"_s, u"s3"_s});
        panel.show();
        auto *combo = panel.findChild<QComboBox *>(u"segmentsReference"_s);
        auto *use = panel.findChild<QPushButton *>(u"segmentsUseMeasured"_s);
        auto pick = [&](const QString &text) {
            const int index = combo->findText(text, Qt::MatchStartsWith);
            QVERIFY2(index >= 0, qPrintable(text));
            combo->setCurrentIndex(index);
            emit combo->activated(index);
        };
        QVERIFY(!use->isVisible());
        const int steps = b.document.undoStack()->count();
        pick(u"Reference 1"_s);
        QCOMPARE(b.document.undoStack()->count(), steps + 1);
        QCOMPARE(b.segment(0).lengthMm, 400.0);
        QCOMPARE(b.segment(1).lengthMm, 55.0); // kept until asked for
        QCOMPARE(b.segment(2).lengthMm, 320.0);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(b.segment(size_t(i)).photoReferenceId, u"r1"_s);
        QVERIFY(use->isVisible());
        use->click();
        QCOMPARE(b.segment(1).lengthMm, 320.0);
        QVERIFY(!use->isVisible());

        pick(u"The nearest"_s);
        QCOMPARE(b.segment(0).photoReferenceId, u"r2"_s); // (600, 200): 391 from r2, 566 from r1
        QCOMPARE(b.segment(1).photoReferenceId, u"r1"_s); // (400, 450): 250 from r1, 500 from r2
        QCOMPARE(b.segment(2).photoReferenceId, u"r2"_s);
        QCOMPARE(b.segment(2).lengthMm, 640.0);
        QCOMPARE(combo->currentText(), u"(different references)"_s);
        verifyLoadable(b.h());
        b.document.undoStack()->undo();
        b.document.undoStack()->undo();
        b.document.undoStack()->undo();
        QVERIFY(b.h().layoutSegments == h.layoutSegments);
        pick(u"Not measured"_s);
        QCOMPARE(b.document.undoStack()->index(), steps); // nothing to change
    }

    void detachesAndJoinsSegments()
    {
        Bench b;
        b.view.drawRoute(u"n1"_s, u"n2"_s, {QPointF(600, 400)});
        b.view.drawRoute(u"n1"_s, u"n3"_s, {});
        const Harness before = b.h();
        // Both come off J1, which stays; nothing is deleted.
        b.view.detachFrom(u"n1"_s);
        QCOMPARE(b.h().layoutSegments.size(), size_t(2));
        QCOMPARE(b.h().layoutNodes.size(), size_t(5));
        QCOMPARE(b.h().wires.size(), before.wires.size());
        for (const LayoutSegment &s : b.h().layoutSegments) {
            QVERIFY(s.nodeA != u"n1"_s && s.nodeB != u"n1"_s);
            QVERIFY(calc::followsPhoto(b.h(), s)); // measured to the new end
        }
        QCOMPARE(b.selection.selection().layoutNodes.size(), 2);
        verifyLoadable(b.h());
        b.document.undoStack()->undo();
        QVERIFY(b.h().layoutSegments == before.layoutSegments);
        QVERIFY(b.h().layoutNodes == before.layoutNodes);
        // One of them.
        b.view.detachFrom(u"n1"_s, {b.segment(1).id});
        QCOMPARE(b.segment(0).nodeA, u"n1"_s);
        QVERIFY(b.segment(1).nodeA != u"n1"_s);
        // Its loose end is not held by anything any more.
        QVERIFY(!detachSegments(b.document.model(), b.segment(1).nodeA, {b.segment(1).id}));
    }

    void resizesAndMovesThePhoto()
    {
        // The route n1-n2 is measured; n3 lies on the photo without being measured.
        Bench b;
        b.view.drawRoute(u"n1"_s, u"n2"_s, {QPointF(600, 400)});
        const Harness before = b.h();
        const double length = b.segment().lengthMm;
        b.view.setTool(LayoutView::Tool::Photo);
        const int steps = b.document.undoStack()->count();

        // The bottom right corner halfway to the top left: everything measured at half size.
        b.drag({1600, 800}, {800, 400});
        QCOMPARE(b.document.undoStack()->count(), steps + 1);
        const double k = b.h().photo->size.width() / 1600;
        QVERIFY(near(k, 0.5, 0.01));
        QVERIFY(near(b.h().photo->size.height() / 800, k, 1e-9));
        QCOMPARE(b.h().photo->position, QPointF(0, 0));
        QCOMPARE(b.h().photo->references[0].a, k * QPointF(100, 600));
        QCOMPARE(b.h().layoutNodes[1].position, k * QPointF(1000, 200));
        QCOMPARE(b.segment().via[0], k * QPointF(600, 400));
        QCOMPARE(b.h().layoutNodes[2].position, QPointF(600, 700));
        QCOMPARE(b.segment().lengthMm, length);
        QVERIFY(calc::followsPhoto(b.h(), b.segment()));
        b.document.undoStack()->undo();
        QVERIFY(b.h().layoutNodes == before.layoutNodes);
        QVERIFY(b.h().photo == before.photo);

        // Moved with Shift: n3 goes along too.
        QTest::mousePress(b.view.viewport(), Qt::LeftButton, Qt::ShiftModifier, b.at({400, 300}));
        QTest::mouseMove(b.view.viewport(), b.at({500, 350}));
        QTest::mouseRelease(b.view.viewport(), Qt::LeftButton, Qt::ShiftModifier, b.at({500, 350}));
        const QPointF by = b.h().photo->position;
        QVERIFY(near(by.x(), 100) && near(by.y(), 50));
        QCOMPARE(b.h().photo->size, QSizeF(1600, 800));
        QCOMPARE(b.h().layoutNodes[2].position, QPointF(600, 700) + by);
        QCOMPARE(b.segment().lengthMm, length);
        verifyLoadable(b.h());
        b.document.undoStack()->undo();

        // A click changes nothing, Esc takes a drag back, and it does not shrink to nothing.
        b.click({400, 300});
        QTest::mousePress(b.view.viewport(), Qt::LeftButton, {}, b.at({1600, 800}));
        QTest::mouseMove(b.view.viewport(), b.at({900, 500}));
        QVERIFY(b.view.layoutScene()->photoRect().width() < 1500);
        QTest::keyClick(&b.view, Qt::Key_Escape);
        QCOMPARE(b.view.layoutScene()->photoRect(), QRectF(0, 0, 1600, 800));
        QTest::mouseRelease(b.view.viewport(), Qt::LeftButton, {}, b.at({900, 500}));
        QVERIFY(b.h().photo == before.photo);
        b.drag({1600, 800}, {-100, -50});
        QCOMPARE(b.h().photo->size.width(), kMinPhotoSize);
    }

    void addedAsLargeAsTheLayout()
    {
        Harness h = sample(); // its points lie 800 x 500 apart
        h.photo.reset();
        for (LayoutNode &n : h.layoutNodes)
            n.position *= 2;
        Bench b(h);
        QTemporaryDir dir;
        QImage image(400, 200, QImage::Format_RGB32);
        image.fill(Qt::darkGreen);
        image.save(dir.filePath(u"a.png"_s));
        QString error;
        QVERIFY(b.view.setPhoto(dir.filePath(u"a.png"_s), &error));
        QVERIFY(near(b.h().photo->size.width(), 1600, 2));
    }

    // The photo is one color in this corner; faded it is closer to the canvas behind it.
    void transparencyFadesThePhoto()
    {
        Bench b;
        auto color = [&](double transparency) {
            b.view.layoutScene()->setPhotoTransparency(transparency);
            QCoreApplication::processEvents();
            return b.view.viewport()->grab().toImage().pixelColor(b.at({1500, 60}));
        };
        const int solid = color(0).lightness();
        const int half = color(0.5).lightness();
        const int faint = color(0.9).lightness();
        QVERIFY2(solid < half && half < faint, qPrintable(u"%1 %2 %3"_s.arg(solid).arg(half).arg(faint)));
    }

    void neverPrinted()
    {
        Document document;
        document.model()->reset(sample());
        SelectionModel selection{document.model()};
        LayoutScene printed(document.model(), &selection); // as the PDF export makes it
        QVERIFY(!printed.isPhotoVisible());
        QVERIFY(printed.photoRect().isEmpty());
    }

    void mainWindowActions()
    {
        Theme theme;
        MainWindow window(&theme);
        window.show();
        auto action = [&](const QString &text) {
            for (QAction *a : window.findChildren<QAction *>()) {
                if (a->text() == text)
                    return a;
            }
            return static_cast<QAction *>(nullptr);
        };
        QAction *route = action(u"Route"_s);
        QVERIFY(route);
        QVERIFY(!route->isEnabled());
        window.findChild<Document *>()->model()->reset(sample());
        QVERIFY(route->isEnabled());
        route->trigger();
        QVERIFY(route->isChecked());
        auto *slider = window.findChild<QSlider *>(u"photoTransparency"_s);
        auto *scene = window.findChild<LayoutView *>()->layoutScene();
        QVERIFY(slider);
        slider->setValue(60);
        QCOMPARE(scene->photoTransparency(), 0.6);
        QVERIFY(!window.findChild<Document *>()->isModified());
        {
            MainWindow next(&theme); // remembered
            QCOMPARE(next.findChild<LayoutView *>()->layoutScene()->photoTransparency(), 0.6);
        }
        QSettings().remove(u"view/photoTransparency"_s);
        action(u"Remove Photo"_s)->trigger();
        QVERIFY(!route->isEnabled());
        QVERIFY(!route->isChecked());
        window.findChild<Document *>()->undoStack()->setClean();
    }

    // As a user sees it: the photo at the size setPhoto() gives it (0.5625 of sample()'s).
    void screenshot()
    {
        const QString dir = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (dir.isEmpty())
            QSKIP("set TBH_SCREENSHOT_DIR to save screenshots");
        Theme theme;
        MainWindow window(&theme);
        window.resize(1500, 900);
        Harness h = sample();
        const QString photo = qEnvironmentVariable("TBH_SCREENSHOT_PHOTO");
        if (!photo.isEmpty())
            h.photo->jpeg = importPhoto(photo, nullptr).value();
        for (int i = 2; i < 6; ++i) {
            Wire w = h.wires[0];
            w.id = u"w%1"_s.arg(i);
            w.baseColor = QStringList{u"BLK"_s, u"BLU"_s, u"GRN"_s, u"YEL"_s}[i - 2];
            h.wires.push_back(w);
        }
        const qreal k = 900.0 / 1600;
        h.photo->size *= k;
        for (LayoutNode &n : h.layoutNodes)
            n.position *= k;
        h.photo->references[0].a *= k;
        h.photo->references[0].b *= k;
        window.findChild<Document *>()->model()->reset(h);
        window.show();
        auto *view = window.findChild<LayoutView *>();
        for (auto *tabs : window.findChildren<QTabWidget *>()) {
            for (int i = 0; i < tabs->count(); ++i) {
                if (tabs->widget(i)->isAncestorOf(view))
                    tabs->setCurrentIndex(i);
            }
        }
        view->drawRoute(u"n1"_s, u"n2"_s, {QPointF(130, 236), QPointF(338, 259), QPointF(534, 225)});
        view->setTool(LayoutView::Tool::Route);
        QTest::qWait(100);
        view->zoomToFit();
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->mapFromScene(338, 394));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->mapFromScene(371, 326));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->mapFromScene(338, 259));
        QTest::qWait(100);
        window.grab().save(dir + u"/layout-photo.png"_s);
        view->setTool(LayoutView::Tool::Photo);
        QTest::qWait(50);
        window.grab().save(dir + u"/layout-photo-size.png"_s);
        view->setTool(LayoutView::Tool::Select);
        for (QGraphicsItem *item : view->scene()->items())
            item->setSelected(true);
        QTest::qWait(50);
        window.grab().save(dir + u"/layout-photo-several.png"_s);
        window.findChild<Document *>()->undoStack()->setClean();
    }
};

QTEST_MAIN(TestLayoutPhoto)
#include "tst_layoutphoto.moc"
