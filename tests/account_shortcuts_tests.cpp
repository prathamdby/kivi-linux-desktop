// Spoken shortcut commands, against the old daemon's requests, checks and replies.

#include <QJsonArray>
#include <QRegularExpression>
#include <QtTest>

#include <tuple>

#include "support/fake_account.h"

using namespace support;

namespace {

const char *kSignIn = "Sign in to manage spoken shortcuts.";
const char *kEmptyTrigger = "Say what you'd speak. The trigger can't be empty.";
const char *kEmptyReplacement = "add the text the trigger should expand to";
const char *kTriggerLimit = "triggers max out at 120 characters";
const char *kReplacementLimit = "replacements max out at 16,000 characters";
const char *kDescriptionLimit = "descriptions max out at 1,000 characters";
const char *kMissingId = "Missing shortcut id.";
const char *kAccountChanged = "Your account changed before Kivi finished this.";

bool waitUntil(const std::function<bool()> &done) {
    return QTest::qWaitFor(done, 5000);
}

bool settled(const AccountRig &rig, const std::shared_ptr<Answer> &answer) {
    return waitUntil([&] { return answer->count >= 1 && !rig.topic("shortcuts").value("loading").toBool(); });
}

QJsonObject bodyOf(const FakeSarvam::Request &request) {
    return QJsonDocument::fromJson(request.body).object();
}

bool isUuid(const QString &text) {
    static const QRegularExpression uuid(
        QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
    return uuid.match(text).hasMatch();
}

QString emoji(int count) {
    return QString::fromUcs4(U"\U0001F600").repeated(count);
}

QJsonObject page(const QString &marker, int activeCount = 1, int activeLimit = 20) {
    return {{"marker", marker},
            {"shortcuts", QJsonArray{QJsonObject{{"id", "s1"},
                                                  {"trigger", marker},
                                                  {"replacement", "text"},
                                                  {"description", ""},
                                                  {"is_active", true}}}},
            {"active_count", activeCount},
            {"active_limit", activeLimit}};
}

QJsonObject shortcutTopic(bool loaded, bool loading, const QString &error, const QJsonArray &shortcuts,
                          int activeCount, int activeLimit) {
    return {{"loaded", loaded},
            {"loading", loading},
            {"error", error},
            {"shortcuts", shortcuts},
            {"activeCount", activeCount},
            {"activeLimit", activeLimit}};
}

const FakeSarvam::Request *last(const AccountRig &rig, const char *method) {
    const FakeSarvam::Request *found = nullptr;
    for (const FakeSarvam::Request &request : rig.sarvam.requests) {
        if (request.path.startsWith("/v1/spoken-shortcuts") && request.method == method)
            found = &request;
    }
    return found;
}

} // namespace

class AccountShortcutsTests : public QObject {
    Q_OBJECT

private slots:
    void signedOutRefusesEveryCommand() {
        AccountRig rig;
        QVERIFY(rig.start());
        for (const QString &command :
             {QString("shortcuts_list"), QString("shortcuts_create"), QString("shortcuts_update"),
              QString("shortcuts_delete")}) {
            const int events = rig.commands.events.size();
            const auto answer = rig.call(command, {{"itemId", "s1"},
                                                    {"trigger", "my number"},
                                                    {"replacement", "000"},
                                                    {"description", "Phone"}});
            QCOMPARE(answer->count, 1);
            QVERIFY(!answer->ok);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kSignIn));
            QCOMPARE(rig.commands.events.size(), events);
        }
        QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), 0);
        QCOMPARE(rig.topic("shortcuts"), shortcutTopic(false, false, {}, {}, 0, 0));
    }

    void listCreateUpdateAndDeleteMatchTheOldRequests() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QCOMPARE(rig.topic("shortcuts"), shortcutTopic(false, false, {}, {}, 0, 0));

        const QJsonObject listed = page("listed");
        const QJsonObject created{{"id", "s9"}, {"trigger", "my number"}, {"replacement", "000 111"}};
        const QJsonObject edited{{"id", "s1"}, {"trigger", "my address"}};
        const QJsonObject removed{{"deleted", true}};
        const QJsonObject after = page("after", 2, 20);
        QStringList order;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (!request.path.startsWith("/v1/spoken-shortcuts"))
                return fakeKivi(request);
            order.append(QString::fromUtf8(request.method) + " " + QString::fromUtf8(request.path));
            if (request.method == "GET")
                return FakeSarvam::Response{200, compactJson(request.path.contains("limit=100") ? after : listed)};
            if (request.method == "POST")
                return FakeSarvam::Response{200, compactJson(created)};
            if (request.method == "PATCH")
                return FakeSarvam::Response{200, compactJson(edited)};
            return FakeSarvam::Response{200, compactJson(removed)};
        };

        const auto read = rig.call("shortcuts_list");
        QVERIFY(settled(rig, read));
        QCOMPARE(read->count, 1);
        QVERIFY(read->ok);
        QCOMPARE(read->result, after);
        QCOMPARE(rig.topic("shortcuts"),
                 shortcutTopic(true, false, {}, after.value("shortcuts").toArray(), 2, 20));
        const FakeSarvam::Request *get = last(rig, "GET");
        QVERIFY(get);
        QCOMPARE(get->path, QByteArray("/v1/spoken-shortcuts?limit=100"));
        QVERIFY(get->body.isEmpty());
        QCOMPARE(get->headers.value("authorization"), QByteArray("Bearer org-jwt"));
        QVERIFY(!get->headers.contains("content-type"));

        const auto added = rig.call("shortcuts_create", {{"trigger", " my number "},
                                                          {"replacement", "  000 111  "},
                                                          {"description", " Phone "}});
        QVERIFY(settled(rig, added));
        QCOMPARE(added->count, 1);
        QVERIFY(added->ok);
        QCOMPARE(added->result, created);
        QCOMPARE(rig.topic("shortcuts").value("shortcuts").toArray(), after.value("shortcuts").toArray());
        const FakeSarvam::Request *post = last(rig, "POST");
        QVERIFY(post);
        QCOMPARE(post->path, QByteArray("/v1/spoken-shortcuts"));
        QCOMPARE(post->headers.value("content-type"), QByteArray("application/json"));
        const QJsonObject createBody = bodyOf(*post);
        QVERIFY(isUuid(createBody.value("creation_id").toString()));
        QCOMPARE(createBody.value("trigger").toString(), QString("my number"));
        QCOMPARE(createBody.value("replacement").toString(), QString("  000 111  "));
        QCOMPARE(createBody.value("description").toString(), QString("Phone"));
        QCOMPARE(createBody.size(), 4);

        const auto changed = rig.call("shortcuts_update", {{"itemId", "s/1"},
                                                            {"trigger", "my address"},
                                                            {"replacement", "14 Demo Street"},
                                                            {"description", ""}});
        QVERIFY(settled(rig, changed));
        QCOMPARE(changed->count, 1);
        QCOMPARE(changed->result, edited);
        const FakeSarvam::Request *patch = last(rig, "PATCH");
        QVERIFY(patch);
        QCOMPARE(patch->path, QByteArray("/v1/spoken-shortcuts/s%2F1"));
        QCOMPARE(bodyOf(*patch), (QJsonObject{{"trigger", "my address"},
                                              {"replacement", "14 Demo Street"},
                                              {"description", ""}}));

        const auto gone = rig.call("shortcuts_delete", {{"itemId", "a/b c"}});
        QVERIFY(settled(rig, gone));
        QCOMPARE(gone->count, 1);
        QCOMPARE(gone->result, removed);
        const FakeSarvam::Request *deleted = last(rig, "DELETE");
        QVERIFY(deleted);
        QCOMPARE(deleted->path, QByteArray("/v1/spoken-shortcuts/a%2Fb%20c"));
        QVERIFY(deleted->body.isEmpty());
        QVERIFY(!deleted->headers.contains("content-type"));
        QCOMPARE(order, QStringList({"GET /v1/spoken-shortcuts?limit=100", "POST /v1/spoken-shortcuts",
                                     "GET /v1/spoken-shortcuts?limit=100", "PATCH /v1/spoken-shortcuts/s%2F1",
                                     "GET /v1/spoken-shortcuts?limit=100", "DELETE /v1/spoken-shortcuts/a%2Fb%20c",
                                     "GET /v1/spoken-shortcuts?limit=100"}));

        const QJsonObject bare{{"shortcuts", QJsonArray{QJsonObject{{"id", "only"}}}}};
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, compactJson(bare)};
            return fakeKivi(request);
        };
        const auto sparse = rig.call("shortcuts_list");
        QVERIFY(settled(rig, sparse));
        QCOMPARE(rig.topic("shortcuts"), shortcutTopic(true, false, {}, bare.value("shortcuts").toArray(), 1, 0));
    }

    void validationMatchesTheOldLimitsAndMessages() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, R"({"shortcuts":[],"active_count":0,"active_limit":20})"};
            return fakeKivi(request);
        };

        const auto refused = [&](const QJsonObject &args) {
            const int sent = rig.sarvam.count("/v1/spoken-shortcuts");
            const int events = rig.commands.events.size();
            return std::tuple{rig.call("shortcuts_create", args), sent, events};
        };
        {
            const auto [answer, sent, events] = refused({{"trigger", " "}, {"replacement", "x"}});
            QCOMPARE(answer->count, 1);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kEmptyTrigger));
            QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), sent);
            QCOMPARE(rig.commands.events.size(), events);
        }
        {
            const auto [answer, sent, events] = refused({{"trigger", emoji(121)}, {"replacement", "   "}});
            QCOMPARE(answer->count, 1);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kEmptyReplacement));
            QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), sent);
        }
        {
            const auto [answer, sent, events] = refused({{"trigger", emoji(121)}, {"replacement", "ok"}});
            QCOMPARE(answer->count, 1);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kTriggerLimit));
            QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), sent);
            Q_UNUSED(events);
        }
        {
            const auto [answer, sent, events] =
                refused({{"trigger", "ok"}, {"replacement", " " + QString(16000, QLatin1Char('a'))}});
            QCOMPARE(answer->count, 1);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kReplacementLimit));
            QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), sent);
            Q_UNUSED(events);
        }
        {
            const auto [answer, sent, events] = refused(
                {{"trigger", "ok"}, {"replacement", "text"}, {"description", QString(1001, QLatin1Char('d'))}});
            QCOMPARE(answer->count, 1);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kDescriptionLimit));
            QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), sent);
            QCOMPARE(rig.commands.events.size(), events);
            QCOMPARE(rig.topic("shortcuts").value("loading").toBool(), false);
        }

        const auto missing = rig.call("shortcuts_update", {{"trigger", "ok"}, {"replacement", "text"}});
        QCOMPARE(missing->count, 1);
        QCOMPARE(missing->error.english(), QString::fromUtf8(kMissingId));
        const auto missingDelete = rig.call("shortcuts_delete");
        QCOMPARE(missingDelete->count, 1);
        QCOMPARE(missingDelete->error.english(), QString::fromUtf8(kMissingId));
        QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts"), 0);

        const QString spoken = emoji(120);
        const auto accepted = rig.call("shortcuts_create", {{"trigger", " " + spoken + " "},
                                                             {"replacement", QString(16000, QLatin1Char('r'))},
                                                             {"description", "  " + QString(1000, QLatin1Char('d')) + "  "}});
        QVERIFY(settled(rig, accepted));
        QVERIFY(accepted->ok);
        const QJsonObject sent = bodyOf(*last(rig, "POST"));
        QCOMPARE(sent.value("trigger").toString(), spoken);
        QCOMPARE(sent.value("replacement").toString().size(), 16000);
        QCOMPARE(sent.value("description").toString().size(), 1000);

        const auto edited = rig.call("shortcuts_update", {{"itemId", "s1"},
                                                           {"trigger", " "},
                                                           {"replacement", "text"}});
        QCOMPARE(edited->count, 1);
        QCOMPARE(edited->error.english(), QString::fromUtf8(kEmptyTrigger));
    }

    void aRefusedSaveDoesNotReload() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const QJsonObject listed = page("kept");
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (!request.path.startsWith("/v1/spoken-shortcuts"))
                return fakeKivi(request);
            if (request.method == "GET")
                return FakeSarvam::Response{200, compactJson(listed)};
            return FakeSarvam::Response{409, R"({"message":"already used"})"};
        };
        const auto read = rig.call("shortcuts_list");
        QVERIFY(settled(rig, read));
        const int gets = rig.sarvam.count("/v1/spoken-shortcuts", "GET");

        const auto refused = rig.call("shortcuts_create", {{"trigger", "my number"},
                                                            {"replacement", "000"},
                                                            {"description", "Phone"}});
        QVERIFY(settled(rig, refused));
        QCOMPARE(refused->count, 1);
        QVERIFY(!refused->ok);
        QCOMPARE(refused->error.english(), QString("already used"));
        QVERIFY(refused->error.source.isEmpty());
        QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts", "GET"), gets);
        QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts", "POST"), 1);
        QCOMPARE(rig.topic("shortcuts"),
                 shortcutTopic(true, false, "already used", listed.value("shortcuts").toArray(), 1, 20));

        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, R"({"shortcuts":[{"id":"fresh"}],"active_count":3,"active_limit":8})"};
            return fakeKivi(request);
        };
        const auto again = rig.call("shortcuts_list");
        QVERIFY(settled(rig, again));
        QCOMPARE(rig.topic("shortcuts").value("error").toString(), QString());
        QCOMPARE(rig.topic("shortcuts").value("activeCount").toInt(), 3);
        QCOMPARE(rig.topic("shortcuts").value("activeLimit").toInt(), 8);
    }

    void twoSavesBackToBackAndASlowListCannotUndoTheLaterOne() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());

        const QJsonObject slow = page("slow");
        const QJsonObject fresh = page("fresh");
        const QJsonObject created{{"created", "yes"}};
        const QJsonObject first{{"created", "one"}};
        const QJsonObject second{{"created", "two"}};
        const QJsonObject afterOne = page("after-one");
        const QJsonObject afterTwo = page("after-two");
        bool holdList = true;
        bool holdFirst = false;
        int posts = 0;
        int followUps = 0;
        QStringList order;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (!request.path.startsWith("/v1/spoken-shortcuts"))
                return fakeKivi(request);
            order.append(QString::fromUtf8(request.method));
            if (request.method == "GET") {
                const bool followUp = order.count("POST") > 0;
                QJsonObject body = slow;
                if (followUp) {
                    ++followUps;
                    body = followUps == 1 ? fresh : followUps == 2 ? afterOne : afterTwo;
                }
                return FakeSarvam::Response{200, compactJson(body), 0, !followUp && holdList};
            }
            ++posts;
            if (posts == 1)
                return FakeSarvam::Response{200, compactJson(created)};
            if (posts == 2)
                return FakeSarvam::Response{200, compactJson(first), 0, holdFirst};
            return FakeSarvam::Response{200, compactJson(second)};
        };

        const auto read = rig.call("shortcuts_list");
        QVERIFY(waitUntil([&] { return rig.sarvam.count("/v1/spoken-shortcuts", "GET") == 1; }));
        QCOMPARE(read->count, 0);

        const auto added = rig.call("shortcuts_create", {{"trigger", "my number"},
                                                          {"replacement", "000"},
                                                          {"description", "Phone"}});
        QTest::qWait(50);
        QCOMPARE(rig.sarvam.count("/v1/spoken-shortcuts", "POST"), 0);
        QCOMPARE(added->count, 0);

        holdList = false;
        rig.sarvam.release();
        QVERIFY(settled(rig, added));
        QCOMPARE(read->count, 1);
        QCOMPARE(added->count, 1);
        QCOMPARE(read->result, slow);
        QCOMPARE(added->result, created);
        QCOMPARE(rig.topic("shortcuts").value("shortcuts").toArray().at(0).toObject().value("trigger").toString(),
                 QString("fresh"));
        QCOMPARE(order, QStringList({"GET", "POST", "GET"}));

        holdFirst = true;
        order.clear();
        const auto one = rig.call("shortcuts_create", {{"trigger", "one"}, {"replacement", "1"}, {"description", ""}});
        QVERIFY(waitUntil([&] { return posts == 2; }));
        const auto two = rig.call("shortcuts_create", {{"trigger", "two"}, {"replacement", "2"}, {"description", ""}});
        QTest::qWait(50);
        QCOMPARE(posts, 2);
        QCOMPARE(one->count, 0);
        QCOMPARE(two->count, 0);

        holdFirst = false;
        rig.sarvam.release();
        QVERIFY(settled(rig, two));
        QCOMPARE(one->count, 1);
        QCOMPARE(two->count, 1);
        QCOMPARE(one->result, first);
        QCOMPARE(two->result, second);
        QCOMPARE(rig.topic("shortcuts").value("shortcuts").toArray().at(0).toObject().value("trigger").toString(),
                 QString("after-two"));
        QCOMPARE(order, QStringList({"POST", "GET", "POST", "GET"}));
        QTest::qWait(50);
        QCOMPARE(one->count, 1);
        QCOMPARE(two->count, 1);
        QCOMPARE(added->count, 1);
    }

    void signOutAnswersASaveThatIsStillWaiting() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.method == "POST" && request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, R"({"id":"held"})", 0, true};
            if (request.path.startsWith("/v1/spoken-shortcuts"))
                return FakeSarvam::Response{200, R"({"shortcuts":[],"active_count":0,"active_limit":0})"};
            return fakeKivi(request);
        };
        const auto save = rig.call("shortcuts_create", {{"trigger", "hold"}, {"replacement", "it"}, {"description", ""}});
        QVERIFY(waitUntil([&] { return rig.sarvam.count("/v1/spoken-shortcuts", "POST") == 1; }));
        const auto out = rig.call("sign_out");
        QCOMPARE(out->count, 1);
        QVERIFY(waitUntil([&] { return save->count == 1; }));
        QVERIFY(!save->ok);
        QCOMPARE(save->error.english(), QString::fromUtf8(kAccountChanged));
        QTest::qWait(50);
        QCOMPARE(save->count, 1);
        QCOMPARE(rig.topic("shortcuts"), shortcutTopic(false, false, {}, {}, 0, 0));
    }
};

QTEST_MAIN(AccountShortcutsTests)
#include "account_shortcuts_tests.moc"
