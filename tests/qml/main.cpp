// SPDX-License-Identifier: MIT
// Qt Quick Test runner. Discovers tst_*.qml under QUICK_TEST_SOURCE_DIR and runs
// them against the app's QML (linked via the resources qrc, so qrc:/src/qml/*;
// including the Theme singleton and the widgets module: resolves).
//
// The setup hook injects a minimal `i18n` context object so widgets that bind to
// i18n.t(...) without a typeof guard (PathFld, ToastHost) render cleanly under
// test instead of logging ReferenceErrors. t() echoes the key back.
#include <QtQuickTest/quicktest.h>
#include <QDateTime>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QObject>
#include <QQmlEngine>
#include <QQmlContext>
#include <QString>
#include <QStringList>
#include <cstdio>
#include <QtQml/qqml.h>

#include "app/tinticon.h"
#include "bridges/isolatedmediaplayer.h"

class I18nStub : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int language MEMBER m_language CONSTANT)
public:
    using QObject::QObject;
    Q_INVOKABLE QString t(const QString &key) const { return key; }
    // The real bridge formats in the app's language; a fixed ISO date is enough here.
    Q_INVOKABLE QString date(qint64 secs) const {
        return QDateTime::fromSecsSinceEpoch(secs).date().toString(Qt::ISODate);
    }
private:
    int m_language = 0;
};

// Release rows the way QmlSearchBridge hands them over: a QVariantList of
// QVariantMaps from C++. A JS array literal in a test is a different thing
// (QML keeps it as JS), and every cost of the real list hid behind that.
class SearchRowsStub : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QVariantList rows(int n) const
    {
        QVariantList out;
        out.reserve(n);
        for (int i = 0; i < n; ++i) {
            QVariantMap m;
            m["name"] = QStringLiteral("Show.S02E%1.1080p.WEB-DL.DDP5.1.H.264-GRP").arg(i % 12 + 1);
            m["sub"] = QStringLiteral("provider"); m["provider"] = QStringLiteral("provider");
            m["sizeStr"] = QStringLiteral("2.3 GB"); m["seeds"] = QString::number(i);
            m["leech"] = QStringLiteral("3"); m["hasSeeds"] = true;
            m["releaseGroup"] = QStringLiteral("GRP"); m["poster"] = QString();
            m["coverHash"] = QStringLiteral("%1").arg(i, 40, 16, QLatin1Char('0'));
            m["seedsN"] = i; m["sizeBytes"] = qlonglong(2000000000) + i;
            m["fromCatalog"] = false; m["uploadDate"] = QString(); m["hasUri"] = true;
            m["season"] = 2; m["episode"] = i % 12 + 1; m["pack"] = false;
            m["quality"] = QStringLiteral("1080p"); m["source"] = QStringLiteral("WEB");
            m["codec"] = QStringLiteral("x264"); m["hdr"] = false;
            m["langs"] = QStringList{ QStringLiteral("EN"), QStringLiteral("PT") };
            m["lang"] = QStringLiteral("EN"); m["dubbed"] = false; m["version"] = QString();
            m["native"] = false; m["audioMode"] = QStringLiteral("original");
            m["trust"] = QStringLiteral("ok"); m["trustWhy"] = QString(); m["trustScore"] = 50;
            out << m;
        }
        return out;
    }
};

class TestSetup : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
public slots:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        // Same faces the app registers. Without them every Theme.fontSans
        // binding misses and Qt rescans the system font families to resolve
        // it, which on a cold macOS font cache turned a two-second run into
        // seventeen minutes — passing, but indistinguishable from a hang.
        for (const char *face : { ":/fonts/IBMPlexSans-Regular.ttf",
                                  ":/fonts/IBMPlexSans-Medium.ttf",
                                  ":/fonts/IBMPlexSans-SemiBold.ttf",
                                  ":/fonts/IBMPlexSans-Bold.ttf",
                                  ":/fonts/NewRocker-Regular.ttf" })
            QFontDatabase::addApplicationFont(QString::fromLatin1(face));
        // Anything that does not name a family asks for "Sans Serif", which is
        // a generic Qt does not have either, and the same rescan follows.
        QGuiApplication::setFont(QFont(QStringLiteral("IBM Plex Sans")));
        engine->rootContext()->setContextProperty(
            QStringLiteral("i18n"), new I18nStub(engine));
        engine->rootContext()->setContextProperty(
            QStringLiteral("searchRowsStub"), new SearchRowsStub(engine));
        qmlRegisterType<IsolatedMediaPlayer>("BATorrent.Media", 1, 0, "IsolatedMediaPlayer");
        qmlRegisterType<TintIcon>("BATorrent.Icons", 1, 0, "TintIcon");
    }
};

// QML reports its errors as warnings and carries on, so a binding loop or a
// TypeError never failed a test: the suite passed while the app logged them.
// They fail the run now. (QString::arg's "argument missing" is left out: the
// i18n stub above hands back keys without placeholders.)
namespace {
QtMessageHandler g_previous = nullptr;
QStringList g_qmlErrors;
void failOnQmlErrors(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    static const QStringList kinds = {
        QStringLiteral("Binding loop detected"), QStringLiteral("TypeError:"),
        QStringLiteral("ReferenceError:"), QStringLiteral("Unable to assign"),
        QStringLiteral("Cannot read property"), QStringLiteral("is not a function"),
        QStringLiteral("non-existent property"), QStringLiteral("is not a type"),
        QStringLiteral("failed to load component") };
    if (type == QtWarningMsg || type == QtCriticalMsg)
        for (const QString &k : kinds)
            if (msg.contains(k)) { g_qmlErrors << msg; break; }
    if (g_previous) g_previous(type, ctx, msg);
}
}

int main(int argc, char **argv)
{
    QTEST_SET_MAIN_SOURCE_PATH
    g_previous = qInstallMessageHandler(failOnQmlErrors);
    TestSetup setup;
    int rc = quick_test_main_with_setup(argc, argv, "batorrent_qml", QUICK_TEST_SOURCE_DIR, &setup);
    if (!g_qmlErrors.isEmpty()) {
        fprintf(stderr, "\nQML errors during the run (%lld):\n", qint64(g_qmlErrors.size()));
        for (const QString &e : g_qmlErrors) fprintf(stderr, "  %s\n", qPrintable(e));
        if (rc == 0) rc = 1;
    }
    return rc;
}

#include "main.moc"
