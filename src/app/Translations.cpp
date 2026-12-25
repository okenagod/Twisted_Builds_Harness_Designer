// SPDX-License-Identifier: GPL-3.0-or-later
#include "Translations.h"

#include "Portable.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTranslator>

#include <memory>

namespace tbh::app {

namespace {

class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::Translations)
};

const QString kBase = QStringLiteral("twisted-harness-designer");
const QString kBuiltIn = QStringLiteral(":/i18n");
constexpr qint64 kMaxFileBytes = 16 * 1024 * 1024;

// "cs", "pt_BR", "zh_Hans": the code becomes part of a file name, so nothing else is let in.
bool isLanguageCode(const QString &code)
{
    static const QRegularExpression pattern(
        QRegularExpression::anchoredPattern(QStringLiteral("[a-z]{2,3}(_[A-Za-z0-9]{2,4}){0,2}")));
    return pattern.match(code).hasMatch();
}

QStringList codesIn(const QString &folder)
{
    QStringList codes;
    const QStringList files = QDir(folder).entryList({kBase + QStringLiteral("_*.qm")}, QDir::Files);
    for (const QString &file : files) {
        const QString code = file.sliced(kBase.size() + 1).chopped(3);
        if (isLanguageCode(code))
            codes << code;
    }
    return codes;
}

// The first of `folders` that has a catalog for `locale` (or a wider one: cs for cs_CZ).
void install(QCoreApplication &app, const QLocale &locale, const QString &base, const QStringList &folders)
{
    auto translator = std::make_unique<QTranslator>();
    for (const QString &folder : folders) {
        if (translator->load(locale, base, QStringLiteral("_"), folder)) {
            translator->setParent(&app);
            QCoreApplication::installTranslator(translator.release());
            return;
        }
    }
}

} // namespace

QString translationsFolder()
{
    return portable::dataLocation() + QStringLiteral("/translations");
}

void installTranslators(QCoreApplication &app, const QString &language)
{
    // The first translator installed is asked last: English fills in what is missing.
    install(app, QLocale(QLocale::English), kBase, {kBuiltIn});
    const QLocale locale = language.isEmpty() ? QLocale() : QLocale(language);
    install(app, locale, QStringLiteral("qtbase"), {QLibraryInfo::path(QLibraryInfo::TranslationsPath)});
    install(app, locale, kBase, {translationsFolder(), kBuiltIn});
}

QStringList availableLanguages()
{
    QStringList codes = codesIn(kBuiltIn) + codesIn(translationsFolder()) + QStringList{QStringLiteral("en")};
    codes.sort();
    codes.removeDuplicates();
    return codes;
}

QString languageName(const QString &code)
{
    const QLocale locale(code);
    const QString name = locale.nativeLanguageName();
    if (locale.language() == QLocale::C || name.isEmpty())
        return code;
    // Qt calls English "American English"; there is only one here.
    if (code == QLatin1String("en"))
        return QStringLiteral("English");
    return code.contains(u'_') ? QStringLiteral("%1 (%2)").arg(name, code) : name;
}

QString addTranslationFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxFileBytes) {
        *error = Tr::tr("The file cannot be read.");
        return {};
    }
    const QByteArray bytes = file.readAll();
    QTranslator catalog;
    if (!catalog.load(reinterpret_cast<const uchar *>(bytes.constData()), int(bytes.size())) || catalog.isEmpty()) {
        *error = Tr::tr("This is not a compiled translation. In Qt Linguist, open the .ts file and choose "
                        "File > Release As to make the .qm file.");
        return {};
    }
    const QString code = QString(catalog.language()).replace(u'-', u'_');
    if (!isLanguageCode(code) || QLocale(code).language() == QLocale::C) {
        *error = Tr::tr("The translation does not say which language it is for. In Qt Linguist, set it in "
                        "Edit > Translation File Settings.");
        return {};
    }
    const QString folder = translationsFolder();
    QSaveFile copy(QStringLiteral("%1/%2_%3.qm").arg(folder, kBase, code));
    if (!QDir().mkpath(folder) || !copy.open(QIODevice::WriteOnly) || copy.write(bytes) != bytes.size()
        || !copy.commit()) {
        *error = Tr::tr("The translation cannot be saved in %1.").arg(QDir::toNativeSeparators(folder));
        return {};
    }
    return code;
}

} // namespace tbh::app
