// Dictionary and memory commands, against the old daemon's requests and replies.

#include <QJsonArray>
#include <QRegularExpression>
#include <QtTest>

#include "support/fake_account.h"

using namespace support;

namespace {

const char *kSignIn = "Sign in to manage memory.";
const char *kNeedWord = "Add a word or name first.";
const char *kStillLoading = "Memory is still loading. Try again.";
const char *kMissingId = "Missing memory id.";
const char *kMissingAlias = "Missing alias id.";
const char *kNeedForm = "Add a wrong form first.";
const char *kMissingTombstone = "Missing tombstone id.";
const char *kAccountChanged = "Your account changed before Kivi finished this.";

bool waitUntil(const std::function<bool()> &done) {
    return QTest::qWaitFor(done, 5000);
}

bool settled(const AccountRig &rig, const std::shared_ptr<Answer> &answer) {
    return waitUntil([&] { return answer->count >= 1 && !rig.topic("memory").value("loading").toBool(); });
}

QJsonObject bodyOf(const FakeSarvam::Request &request) {
    return QJsonDocument::fromJson(request.body).object();
}

bool isUuid(const QString &text) {
    static const QRegularExpression uuid(
        QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
    return uuid.match(text).hasMatch();
}

QJsonObject forestWith(const QString &marker, const QJsonArray &categories) {
    return {{"marker", marker},
            {"scope_catalog", QJsonArray{QJsonObject{{"id", "scope-all"}, {"scope_type", "everywhere"}}}},
            {"dictionary_metadata",
             QJsonObject{{"terms", QJsonArray{QJsonObject{{"object_id", "m1"}, {"categories", categories}}}}}},
            {"trees", QJsonArray{}}};
}

QJsonObject memoryTopic(bool loaded, bool loading, const QString &error, const QJsonObject &forest) {
    return {{"loaded", loaded}, {"loading", loading}, {"error", error}, {"forest", forest}};
}

const FakeSarvam::Request *last(const AccountRig &rig, const char *method) {
    const FakeSarvam::Request *found = nullptr;
    for (const FakeSarvam::Request &request : rig.sarvam.requests) {
        if (request.path.startsWith("/v1/memory-forest") && request.method == method)
            found = &request;
    }
    return found;
}

} // namespace

class AccountMemoryTests : public QObject {
    Q_OBJECT

private slots:
    void signedOutRefusesEveryCommand() {
        AccountRig rig;
        QVERIFY(rig.start());
        const QStringList commands{"memory_get", "memory_create", "memory_update", "memory_delete",
                                   "memory_add_alias", "memory_delete_alias", "memory_set_learning",
                                   "memory_restore"};
        for (const QString &command : commands) {
            const int events = rig.commands.events.size();
            const auto answer = rig.call(command, {{"itemId", "m1"},
                                                    {"ownerId", "m1"},
                                                    {"canonicalWords", "Kivi"},
                                                    {"heardForm", "keevee"}});
            QCOMPARE(answer->count, 1);
            QVERIFY(!answer->ok);
            QCOMPARE(answer->error.english(), QString::fromUtf8(kSignIn));
            QCOMPARE(rig.commands.events.size(), events);
        }
        QCOMPARE(rig.sarvam.count("/v1/memory-forest"), 0);
        QCOMPARE(rig.topic("memory"), memoryTopic(false, false, {}, {}));
    }

    void readLoadsTheForestAndACreateBeforeThatIsRefused() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QCOMPARE(rig.topic("memory"), memoryTopic(false, false, {}, {}));
        QCOMPARE(rig.sarvam.count("/v1/memory-forest"), 0);

        const auto early = rig.call("memory_create", {{"canonicalWords", " Sarvam "},
                                                       {"description", " The company "},
                                                       {"category", "technical_terms"},
                                                       {"heardForm", " serve em "}});
        QCOMPARE(early->count, 1);
        QVERIFY(!early->ok);
        QCOMPARE(early->error.english(), QString::fromUtf8(kStillLoading));
        QCOMPARE(rig.sarvam.count("/v1/memory-forest"), 0);
        QCOMPARE(rig.topic("memory"), memoryTopic(false, false, {}, {}));

        const auto read = rig.call("memory_get");
        QVERIFY(settled(rig, read));
        QCOMPARE(read->count, 1);
        QVERIFY(read->ok);
        const QJsonObject forest = read->result;
        QVERIFY(forest.contains("scope_catalog"));
        QCOMPARE(rig.topic("memory"), memoryTopic(true, false, {}, forest));
        const FakeSarvam::Request *get = last(rig, "GET");
        QVERIFY(get);
        QCOMPARE(get->path, QByteArray("/v1/memory-forest?dictionary_metadata=1"));
        QVERIFY(get->body.isEmpty());
        QCOMPARE(get->headers.value("accept"), QByteArray("application/json"));
        QCOMPARE(get->headers.value("authorization"), QByteArray("Bearer org-jwt"));
        QVERIFY(!get->headers.contains("content-type"));

        const auto again = rig.call("memory_get");
        QVERIFY(settled(rig, again));
        QCOMPARE(again->count, 1);
        QCOMPARE(again->result, forest);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 2);
    }

    void mutationsSendTheOldRequestsAndApplyTheForest() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto read = rig.call("memory_get");
        QVERIFY(settled(rig, read));
        const QJsonObject forest = read->result;

        const auto created = rig.call("memory_create", {{"canonicalWords", " Sarvam "},
                                                         {"description", " The company "},
                                                         {"category", "technical_terms"},
                                                         {"heardForm", " serve em "}});
        QVERIFY(settled(rig, created));
        QCOMPARE(created->count, 1);
        QVERIFY(created->ok);
        QCOMPARE(created->result, forest);
        QCOMPARE(rig.topic("memory"), memoryTopic(true, false, {}, forest));
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 1);
        const FakeSarvam::Request *post = last(rig, "POST");
        QVERIFY(post);
        QCOMPARE(post->path, QByteArray("/v1/memory-forest?dictionary_metadata=1"));
        QCOMPARE(post->headers.value("content-type"), QByteArray("application/json"));
        const QJsonObject createBody = bodyOf(*post);
        QVERIFY(isUuid(createBody.value("creation_id").toString()));
        QCOMPARE(createBody.value("canonical_words").toString(), QString("Sarvam"));
        QCOMPARE(createBody.value("description").toString(), QString("The company"));
        QCOMPARE(createBody.value("categories").toArray(), QJsonArray{"technical_terms"});
        QCOMPARE(createBody.value("scope_refs").toArray(), QJsonArray{"scope-all"});
        QCOMPARE(createBody.value("learning_enabled").toBool(), true);
        const QJsonArray aliases = createBody.value("heard_aliases").toArray();
        QCOMPARE(aliases.size(), 1);
        const QJsonObject alias = aliases.at(0).toObject();
        QVERIFY(isUuid(alias.value("creation_id").toString()));
        QVERIFY(alias.value("creation_id").toString() != createBody.value("creation_id").toString());
        QCOMPARE(alias.value("heard_form").toString(), QString("serve em"));

        const auto unnamed = rig.call("memory_create", {{"canonicalWords", "Kivi"}, {"category", " Other "}});
        QVERIFY(settled(rig, unnamed));
        const QJsonObject unnamedBody = bodyOf(*last(rig, "POST"));
        QCOMPARE(unnamedBody.value("description").toString(), QString("Kivi"));
        QCOMPARE(unnamedBody.value("categories").toArray(), QJsonArray{});
        QVERIFY(!unnamedBody.contains("heard_aliases"));

        const auto edited = rig.call("memory_update", {{"itemId", "m1"},
                                                        {"canonicalWords", "Kivi"},
                                                        {"description", "Dictation"},
                                                        {"category", "people"}});
        QVERIFY(settled(rig, edited));
        QCOMPARE(edited->count, 1);
        QCOMPARE(edited->result, forest);
        const FakeSarvam::Request *patch = last(rig, "PATCH");
        QVERIFY(patch);
        QCOMPARE(patch->path, QByteArray("/v1/memory-forest/objects/m1?dictionary_metadata=1"));
        QCOMPARE(bodyOf(*patch), (QJsonObject{{"canonical_words", "Kivi"},
                                              {"description", "Dictation"},
                                              {"categories", QJsonArray{"people"}}}));
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 1);

        const auto forgotten = rig.call("memory_delete", {{"itemId", "a/b c"}});
        QVERIFY(settled(rig, forgotten));
        QCOMPARE(forgotten->count, 1);
        const FakeSarvam::Request *deleted = last(rig, "DELETE");
        QVERIFY(deleted);
        QCOMPARE(deleted->path,
                 QByteArray("/v1/memory-forest/objects/a%2Fb%20c?dictionary_metadata=1&mode=object"));
        QVERIFY(deleted->body.isEmpty());

        const auto wrong = rig.call("memory_add_alias", {{"ownerId", "m1"}, {"heardForm", " kiwi "}});
        QVERIFY(settled(rig, wrong));
        const FakeSarvam::Request *aliasPost = last(rig, "POST");
        QVERIFY(aliasPost);
        QCOMPARE(aliasPost->path, QByteArray("/v1/memory-forest/objects/m1/aliases?dictionary_metadata=1"));
        const QJsonObject aliasBody = bodyOf(*aliasPost);
        QVERIFY(isUuid(aliasBody.value("creation_id").toString()));
        QCOMPARE(aliasBody.value("heard_form").toString(), QString("kiwi"));
        QCOMPARE(aliasBody.size(), 2);

        const auto dropped = rig.call("memory_delete_alias", {{"itemId", "a1"}});
        QVERIFY(settled(rig, dropped));
        QCOMPARE(last(rig, "DELETE")->path,
                 QByteArray("/v1/memory-forest/objects/a1?dictionary_metadata=1&mode=object"));

        const auto stopped = rig.call("memory_set_learning", {{"itemId", "m1"}, {"learningEnabled", false}});
        QVERIFY(settled(rig, stopped));
        const FakeSarvam::Request *put = last(rig, "PUT");
        QVERIFY(put);
        QCOMPARE(put->path, QByteArray("/v1/memory-forest/objects/m1/learning-enabled?dictionary_metadata=1"));
        QCOMPARE(bodyOf(*put), (QJsonObject{{"learning_enabled", false}}));

        const auto omitted = rig.call("memory_set_learning", {{"itemId", "m1"}});
        QVERIFY(settled(rig, omitted));
        QCOMPARE(bodyOf(*last(rig, "PUT")), (QJsonObject{{"learning_enabled", true}}));

        const auto restored = rig.call("memory_restore", {{"itemId", "t/1"}});
        QVERIFY(settled(rig, restored));
        const FakeSarvam::Request *restore = last(rig, "POST");
        QVERIFY(restore);
        QCOMPARE(restore->path, QByteArray("/v1/memory-forest/tombstones/t%2F1/restore?dictionary_metadata=1"));
        QCOMPARE(restore->body, QByteArray("{}"));
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 1);
    }

    void validationRefusesBeforeARequest() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto read = rig.call("memory_get");
        QVERIFY(settled(rig, read));
        const int sent = rig.sarvam.count("/v1/memory-forest");
        const int events = rig.commands.events.size();

        const auto cases = QList<QPair<QString, QJsonObject>>{
            {"memory_create", {{"canonicalWords", "  "}}},
            {"memory_update", {{"itemId", ""}, {"canonicalWords", "Kivi"}}},
            {"memory_update", {{"itemId", "m1"}, {"canonicalWords", " "}}},
            {"memory_delete", {}},
            {"memory_add_alias", {{"ownerId", ""}, {"heardForm", "kiwi"}}},
            {"memory_add_alias", {{"ownerId", "m1"}, {"heardForm", " "}}},
            {"memory_delete_alias", {}},
            {"memory_set_learning", {}},
            {"memory_restore", {}},
        };
        const QStringList messages{kNeedWord, kNeedWord, kNeedWord, kMissingId, kNeedForm,
                                   kNeedForm, kMissingAlias, kMissingId, kMissingTombstone};
        for (int i = 0; i < cases.size(); ++i) {
            const auto answer = rig.call(cases.at(i).first, cases.at(i).second);
            QCOMPARE(answer->count, 1);
            QVERIFY(!answer->ok);
            QCOMPARE(answer->error.english(), messages.at(i));
        }
        QCOMPARE(rig.sarvam.count("/v1/memory-forest"), sent);
        QCOMPARE(rig.commands.events.size(), events);
        QCOMPARE(rig.topic("memory").value("error").toString(), QString());
    }

    void aRefusedSaveKeepsTheForestAndTheError() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const QJsonObject loaded = forestWith("loaded", {"technical_terms"});
        int gets = 0;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (!request.path.startsWith("/v1/memory-forest"))
                return fakeKivi(request);
            if (request.method == "GET") {
                ++gets;
                if (gets == 1)
                    return FakeSarvam::Response{200, compactJson(loaded)};
                return FakeSarvam::Response{500, "{}"};
            }
            return FakeSarvam::Response{403, R"({"error":"not allowed"})"};
        };

        const auto read = rig.call("memory_get");
        QVERIFY(settled(rig, read));
        QCOMPARE(rig.topic("memory"), memoryTopic(true, false, {}, loaded));

        const auto refused = rig.call("memory_update", {{"itemId", "m1"},
                                                         {"canonicalWords", "Kivi"},
                                                         {"description", "Dictation"},
                                                         {"category", "people"}});
        QVERIFY(settled(rig, refused));
        QCOMPARE(refused->count, 1);
        QVERIFY(!refused->ok);
        QCOMPARE(refused->error.english(), QString("not allowed"));
        QVERIFY(refused->error.source.isEmpty());
        QCOMPARE(rig.topic("memory"), memoryTopic(true, false, "not allowed", loaded));
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "GET"), 1);

        const auto failedRead = rig.call("memory_get");
        QVERIFY(settled(rig, failedRead));
        QCOMPARE(failedRead->count, 1);
        QVERIFY(!failedRead->ok);
        QCOMPARE(failedRead->error.english(), QString("Request failed (HTTP 500)."));
        QCOMPARE(rig.topic("memory").value("loaded").toBool(), true);
        QCOMPARE(rig.topic("memory").value("forest").toObject(), loaded);
        QCOMPARE(rig.topic("memory").value("error").toString(), QString("Request failed (HTTP 500)."));

        const int events = rig.commands.events.size();
        const auto stillInvalid = rig.call("memory_create", {{"canonicalWords", " "}});
        QCOMPARE(stillInvalid->count, 1);
        QCOMPARE(stillInvalid->error.english(), QString::fromUtf8(kNeedWord));
        QCOMPARE(rig.commands.events.size(), events);
        QCOMPARE(rig.topic("memory").value("error").toString(), QString("Request failed (HTTP 500)."));
    }

    void twoSavesBackToBackAndASlowListCannotUndoTheLaterOne() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());

        const QJsonObject listed = forestWith("list", {"technical_terms", "people"});
        const QJsonObject saved = forestWith("save", {"technical_terms"});
        const QJsonObject first = forestWith("first", {"people", "places"});
        const QJsonObject second = forestWith("second", {"entities"});
        bool holdList = true;
        bool holdFirstSave = false;
        int patches = 0;
        QStringList order;
        rig.sarvam.respond = [&](const FakeSarvam::Request &request) {
            if (!request.path.startsWith("/v1/memory-forest"))
                return fakeKivi(request);
            order.append(QString::fromUtf8(request.method));
            if (request.method == "GET")
                return FakeSarvam::Response{200, compactJson(listed), 0, holdList};
            ++patches;
            if (patches == 1)
                return FakeSarvam::Response{200, compactJson(saved)};
            if (patches == 2)
                return FakeSarvam::Response{200, compactJson(first), 0, holdFirstSave};
            return FakeSarvam::Response{200, compactJson(second)};
        };

        const auto read = rig.call("memory_get");
        QVERIFY(waitUntil([&] { return rig.sarvam.count("/v1/memory-forest", "GET") == 1; }));
        QCOMPARE(read->count, 0);
        QCOMPARE(rig.topic("memory"), memoryTopic(false, true, {}, {}));

        const auto later = rig.call("memory_update", {{"itemId", "m1"},
                                                       {"canonicalWords", "Kivi"},
                                                       {"description", "Dictation"},
                                                       {"category", "places"}});
        QTest::qWait(50);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "PATCH"), 0);
        QCOMPARE(later->count, 0);

        holdList = false;
        rig.sarvam.release();
        QVERIFY(settled(rig, later));
        QCOMPARE(read->count, 1);
        QCOMPARE(later->count, 1);
        QVERIFY(read->ok);
        QCOMPARE(read->result, listed);
        QVERIFY(later->ok);
        QCOMPARE(later->result, saved);
        QCOMPARE(rig.topic("memory"), memoryTopic(true, false, {}, saved));
        QCOMPARE(order, QStringList({"GET", "PATCH"}));
        QCOMPARE(bodyOf(*last(rig, "PATCH")).value("categories").toArray(),
                 (QJsonArray{"technical_terms", "people"}));

        holdFirstSave = true;
        order.clear();
        const auto save = rig.call("memory_update", {{"itemId", "m1"},
                                                      {"canonicalWords", "Kept"},
                                                      {"description", "First"},
                                                      {"category", "entities"}});
        QVERIFY(waitUntil([&] { return rig.sarvam.count("/v1/memory-forest", "PATCH") == 2; }));
        QCOMPARE(bodyOf(*last(rig, "PATCH")).value("categories").toArray(), QJsonArray{"entities"});
        const auto behind = rig.call("memory_update", {{"itemId", "m1"},
                                                        {"canonicalWords", "Later"},
                                                        {"description", "Second"},
                                                        {"category", "places"}});
        QTest::qWait(50);
        QCOMPARE(rig.sarvam.count("/v1/memory-forest", "PATCH"), 2);
        QCOMPARE(save->count, 0);
        QCOMPARE(behind->count, 0);

        holdFirstSave = false;
        rig.sarvam.release();
        QVERIFY(settled(rig, behind));
        QCOMPARE(save->count, 1);
        QCOMPARE(behind->count, 1);
        QCOMPARE(save->result, first);
        QCOMPARE(behind->result, second);
        QCOMPARE(rig.topic("memory"), memoryTopic(true, false, {}, second));
        QCOMPARE(order, QStringList({"PATCH", "PATCH"}));
        QCOMPARE(bodyOf(*last(rig, "PATCH")).value("canonical_words").toString(), QString("Later"));
        QCOMPARE(bodyOf(*last(rig, "PATCH")).value("categories").toArray(),
                 QJsonArray({"people", "places"}));
        QTest::qWait(50);
        QCOMPARE(save->count, 1);
        QCOMPARE(behind->count, 1);
        QCOMPARE(read->count, 1);
    }

    void signOutAnswersASaveThatIsStillWaiting() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        const auto read = rig.call("memory_get");
        QVERIFY(settled(rig, read));

        rig.sarvam.respond = [](const FakeSarvam::Request &request) {
            if (request.path.startsWith("/v1/memory-forest"))
                return FakeSarvam::Response{200, "{}", 0, true};
            return fakeKivi(request);
        };
        const auto save = rig.call("memory_delete", {{"itemId", "m1"}});
        QVERIFY(waitUntil([&] { return rig.sarvam.count("/v1/memory-forest", "DELETE") == 1; }));
        const auto out = rig.call("sign_out");
        QCOMPARE(out->count, 1);
        QVERIFY(waitUntil([&] { return save->count == 1; }));
        QVERIFY(!save->ok);
        QCOMPARE(save->error.english(), QString::fromUtf8(kAccountChanged));
        QTest::qWait(50);
        QCOMPARE(save->count, 1);
        QCOMPARE(rig.topic("memory"), memoryTopic(false, false, {}, {}));
    }
};

QTEST_MAIN(AccountMemoryTests)
#include "account_memory_tests.moc"
