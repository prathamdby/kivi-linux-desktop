// The account module inside the real service, driven through its socket.

#include <QtTest>

#include "account/account.h"
#include "ipc/client.h"

#include "support/fake_kivi.h"
#include "support/files.h"
#include "support/service_fakes.h"

using namespace support;

class AccountServiceTests : public QObject {
    Q_OBJECT

private slots:
    void signInReadsAndSignOutThroughTheSocket() {
        ServiceProfile profile;
        FakeSarvam sarvam;
        sarvam.respond = fakeKivi;
        QVERIFY(sarvam.start(profile.dir.path() + "/tls"));
        ServiceFakes fakes;
        kivi::service::Config config = fakes.config();
        config.makeAccount = [](const kivi::service::AccountParts &parts) {
            return std::make_unique<kivi::account::Account>(parts.endpoints, parts.timings, parts.history,
                                                            parts.recordings, parts.clipboard, parts.textRing,
                                                            parts.notices);
        };
        kivi::service::Service service(config);
        QVERIFY(service.listen());

        QHash<QString, QJsonObject> topics;
        kivi::ipc::Client client;
        connect(&client, &kivi::ipc::Client::event, this,
                [&](const QString &topic, const QJsonObject &payload) { topics.insert(topic, payload); });
        client.connectToService();
        QTRY_VERIFY(client.connected());
        const auto state = [&] { return topics.value("state").value("state").toObject(); };
        QObject context;
        int replies = 0;
        bool ok = false;
        QJsonObject result;
        const auto send = [&](const QString &command, const QJsonObject &request) {
            const int before = replies;
            client.request(command, request, &context, [&](bool accepted, const QJsonObject &body, const Message &) {
                ++replies;
                ok = accepted;
                result = body;
            });
            return QTest::qWaitFor([&] { return replies > before; }, 5000);
        };

        QVERIFY(send("login_password", {{"email", "demo@example.com"}, {"password", "wrong"}}));
        QVERIFY(ok);
        QVERIFY(result.value("busy").toBool());
        QTRY_COMPARE(state().value("error").toString(), QString("The provided credentials are invalid."));

        QVERIFY(send("login_password", {{"email", "demo@example.com"}, {"password", "secret"}}));
        QTRY_VERIFY(state().value("signedIn").toBool());
        QCOMPARE(state().value("error").toString(), QString());
        QTRY_VERIFY(topics.value("privacy").value("loaded").toBool());
        QTRY_VERIFY(topics.value("usage").value("loaded").toBool());
        QTRY_COMPARE(topics.value("clipboard").value("owner").toString(), QString("user-1"));
        QVERIFY(send("memory_get", {}));
        QVERIFY(ok);
        QVERIFY(topics.value("memory").value("loaded").toBool());

        QVERIFY(send("sign_out", {}));
        QVERIFY(ok);
        QVERIFY(!result.value("signedIn").toBool());
        QTRY_COMPARE(topics.value("clipboard").value("owner").toString(), QString());
        QTRY_VERIFY(!topics.value("privacy").value("loaded").toBool());
        QCOMPARE(fakes.take->signOuts, 1);
        QVERIFY(send("memory_get", {}));
        QVERIFY(!ok);
    }
};

QTEST_MAIN(AccountServiceTests)
#include "account_service_tests.moc"
