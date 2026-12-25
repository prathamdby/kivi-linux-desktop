// Whether "Read nearby text" starts on.

#include "store/screen_context_default.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "support/files.h"

using namespace Qt::StringLiterals;

namespace {

bool writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    return support::write(path, data);
}

} // namespace

class StoreScreenContextTests : public QObject {
    Q_OBJECT

private slots:
    void screenContextDefault() {
        using namespace kivi::store;
        QTemporaryDir dir;
        const QString settings = dir.path() + u"/settings.json"_s;
        const QString credentials = dir.path() + u"/session.json"_s;
        const QString history = dir.path() + u"/history.sqlite"_s;
        InstallKind kind = InstallKind::ExistingUser;
        QVERIFY(resolveScreenContextForFiles(settings, credentials, history, false, &kind));
        QCOMPARE(kind, InstallKind::NewInstall);
        QVERIFY(!resolveScreenContextForFiles(settings, credentials, history, true));
        QVERIFY(writeFile(credentials, "login"));
        QVERIFY(looksLikeExistingInstall(settings, credentials, history));
        QVERIFY(!resolveScreenContextForFiles(settings, credentials, history));
        QVERIFY(writeFile(history, "db"));
        QVERIFY(!resolveScreenContextForFiles(settings, credentials, history));
        QVERIFY(writeFile(settings, "{\"screenContext\":true}"));
        QVERIFY(resolveScreenContextForFiles(settings, credentials, history));
        QVERIFY(writeFile(settings, "{}"));
        QVERIFY(!resolveScreenContextForFiles(settings, credentials, history));
        QVERIFY(writeFile(settings, "not json"));
        QVERIFY(!resolveScreenContextForFiles(settings, credentials, history));
        QVERIFY(!resolveScreenContext({{"screenContext", false}}, InstallKind::NewInstall));
        QVERIFY(resolveScreenContext({}, InstallKind::NewInstall));
        QVERIFY(!resolveScreenContext({}, InstallKind::ExistingUser));
    }
};

QTEST_GUILESS_MAIN(StoreScreenContextTests)
#include "store_screen_context_tests.moc"
