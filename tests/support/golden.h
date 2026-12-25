#pragma once

#include "fake_kivi.h"
#include "harness.h"
#include "desktop/desktop.h"
#include "desktop/input/wtype.h"
#include "desktop/wayland/wl_clipboard.h"
#include "desktop/window/compositors.h"
#include "store/sealed_file.h"
#include "store/securestore.h"
#include "transport.h"

#include <QDateTime>
#include <QDirIterator>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlRecord>

namespace support {

// The content of every file under the profile, with databases and the
// encrypted clipboard opened, so two runs can be compared.
inline QJsonObject profileFiles(const QString &root) {
    QJsonObject files;
    for (const char *folder : {"config", "data"}) {
        QDirIterator walk(root + "/" + folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (walk.hasNext()) {
            const QString path = walk.next();
            const QString name = path.mid(root.size() + 1);
            if (name.endsWith(QLatin1String("-journal")) || name.endsWith(QLatin1String("-wal"))
                || name.endsWith(QLatin1String("-shm")))
                continue;
            if (name.endsWith(QLatin1String(".sqlite"))) {
                QJsonObject tables;
                {
                    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("golden"));
                    db.setDatabaseName(path);
                    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
                    db.open();
                    for (const QString &table : db.tables()) {
                        QJsonArray rows;
                        QSqlQuery query(db);
                        query.exec(QStringLiteral("SELECT * FROM %1 ORDER BY rowid").arg(table));
                        while (query.next()) {
                            QJsonObject row;
                            for (int i = 0; i < query.record().count(); ++i)
                                row.insert(query.record().fieldName(i), QJsonValue::fromVariant(query.value(i)));
                            rows.append(row);
                        }
                        tables.insert(table, rows);
                    }
                }
                QSqlDatabase::removeDatabase(QStringLiteral("golden"));
                files.insert(name, tables);
                continue;
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            QByteArray raw = file.readAll();
            if (name.endsWith(QLatin1String(".key"))) {
                files.insert(name, QStringLiteral("<key>"));
                continue;
            }
            if (Kivi::SecureStore::isEncrypted(raw)) {
                kivi::store::SealedFile sealed(file.fileName(), QStringLiteral("clipboard"));
                const QByteArray plain = sealed.read().bytes;
                if (sealed.state() != kivi::store::SealedFile::State::Read) {
                    files.insert(name, QStringLiteral("<unreadable>"));
                    continue;
                }
                files.insert(name, QJsonObject{{"encrypted", QJsonDocument::fromJson(plain).object()}});
                continue;
            }
            const QJsonDocument json = QJsonDocument::fromJson(raw);
            files.insert(name, json.isObject() ? QJsonValue(json.object()) : QJsonValue(QString::fromUtf8(raw)));
        }
    }
    return files;
}

// The real desktop layer over the stand-in tools: hyprctl names the window,
// wl-paste and wl-copy are the clipboard and wtype types.
inline std::unique_ptr<DesktopPort> desktopOnFakeTools() {
    return kivi::desktop::Desktop::create([] {
        kivi::desktop::Backends backends;
        backends.windows = kivi::desktop::makeHyprlandTracker();
        backends.clipboard = kivi::desktop::makeWlClipboard();
        backends.keys = kivi::desktop::makeWtypeKeys();
        return backends;
    });
}

// A service whose desktop is stand-in tools: the clipboard watcher stays
// running, copies land in <dir>/copied and the browser's address in <dir>/browser.
inline bool startService(DaemonHarness &harness, bool signedIn) {
    const QString dir = harness.dir.path();
    const QString bin = dir + "/bin";
    const QByteArray quoted = dir.toUtf8();
    if (signedIn && !writeDemoSession(dir + "/data"))
        return false;
    harness.sarvam.respond = fakeKivi;
    harness.makeDesktop = desktopOnFakeTools;
    return writeFakeDesktopTools(bin, dir)
           && writeExecutable(bin + "/wl-paste", "#!/bin/bash\nif [[ \"$*\" == *--watch* ]]; then echo \"$$ $*\" >>'"
                                                     + quoted + "/watchers'; exec sleep 60; fi\nexit 0\n")
           && writeExecutable(bin + "/wl-copy", "#!/bin/bash\ncat >'" + quoted + "/copied'\n")
           && writeExecutable(bin + "/xdg-open", "#!/bin/bash\nprintf '%s' \"$1\" >'" + quoted + "/browser'\n")
           && harness.sarvam.start(dir + "/tls") && harness.restart();
}

#define VERIFY_GOLDEN(recorder, name) \
    do { \
        QString problem; \
        QVERIFY2(support::matchesGolden(name, (recorder).normalized(), &problem), qPrintable(problem)); \
    } while (false)

// Replaces what differs between two runs of the same code: the temporary
// folder, ports, times close to now and generated ids.
class Normalizer {
public:
    explicit Normalizer(const QString &dir) : m_dir(dir) {}

    QJsonValue operator()(const QJsonValue &value) {
        if (value.isObject()) {
            const QJsonObject object = value.toObject();
            QJsonObject out;
            for (auto it = object.begin(); it != object.end(); ++it) {
                const bool duration = it.key() == QLatin1String("durationMs") || it.key() == QLatin1String("duration_ms");
                out.insert(text(it.key()), duration ? QJsonValue(QStringLiteral("<ms>")) : (*this)(it.value()));
            }
            return out;
        }
        if (value.isArray()) {
            QJsonArray out;
            for (const QJsonValue &item : value.toArray())
                out.append((*this)(item));
            return out;
        }
        return value.isString() ? QJsonValue(text(value.toString())) : value;
    }

private:
    QString text(QString value) {
        value.replace(m_dir, QStringLiteral("<dir>"));
        static const QRegularExpression port(QStringLiteral("127\\.0\\.0\\.1:(?!51234)\\d+"));
        value.replace(port, QStringLiteral("127.0.0.1:<port>"));
        static const QRegularExpression time(
            QStringLiteral("\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d(\\.\\d+)?(Z|[+-]\\d\\d:\\d\\d)?"));
        for (qsizetype from = 0;;) {
            const QRegularExpressionMatch match = time.match(value, from);
            if (!match.hasMatch())
                break;
            const QDateTime parsed = QDateTime::fromString(match.captured(), Qt::ISODateWithMs);
            if (qAbs(parsed.secsTo(QDateTime::currentDateTimeUtc())) < 2 * 24 * 3600) {
                value.replace(match.capturedStart(), match.capturedLength(), QStringLiteral("<now>"));
                from = match.capturedStart() + 5;
            } else {
                from = match.capturedEnd();
            }
        }
        static const QRegularExpression uuid(
            QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}"));
        for (;;) {
            const QRegularExpressionMatch match = uuid.match(value);
            if (!match.hasMatch())
                return value;
            if (!m_ids.contains(match.captured()))
                m_ids.append(match.captured());
            value.replace(match.capturedStart(), match.capturedLength(),
                          QStringLiteral("<uuid-%1>").arg(m_ids.indexOf(match.captured()) + 1));
        }
    }

    QString m_dir;
    QStringList m_ids;
};

// Runs commands against a harness and records what each one caused: the reply,
// the events, the server requests and the files written.
class Recorder {
public:
    explicit Recorder(DaemonHarness &harness) : m_harness(harness) {}

    bool open() {
        if (!m_transport.open())
            return false;
        settle();
        for (const QJsonObject &event : std::as_const(m_transport.events))
            m_last.insert(Transport::topic(event), event);
        m_events = m_transport.events.size();
        m_requests = m_harness.sarvam.requests.size();
        m_files = profileFiles(m_harness.dir.path());
        return true;
    }

    // Sends one command and returns its reply.
    QJsonObject run(const QString &step, const QString &command, const QJsonObject &args = {}) {
        m_transport.send(command, args);
        record(step, [&] {
            return QTest::qWaitFor([this] {
                m_transport.read();
                return m_transport.replies.size() > m_replies;
            }, 5000);
        });
        QJsonObject entry = m_steps.last().toObject();
        entry.insert("command", command);
        if (!args.isEmpty())
            entry.insert("args", args);
        m_steps.replace(m_steps.size() - 1, entry);
        return entry.value("reply").toObject();
    }

    // Records what something other than a command caused.
    void observe(const QString &step, const std::function<bool()> &action) { record(step, action); }

    QJsonArray steps() const { return m_steps; }

    QJsonValue normalized() { return Normalizer(m_harness.dir.path())(m_steps); }

    // Waits until the service has been quiet for a moment.
    void settle() {
        QElapsedTimer quiet;
        QElapsedTimer total;
        quiet.start();
        total.start();
        qsizetype seen = -1;
        while (quiet.elapsed() < 300 && total.elapsed() < 8000) {
            QTest::qWait(20);
            m_transport.read();
            const qsizetype now = m_transport.events.size() + m_transport.replies.size()
                                  + m_harness.sarvam.requests.size();
            if (now != seen) {
                seen = now;
                quiet.restart();
            }
        }
    }

private:
    void record(const QString &step, const std::function<bool()> &action) {
        QJsonObject entry{{"step", step}};
        if (!action())
            entry.insert("timedOut", true);
        settle();
        if (m_transport.replies.size() > m_replies) {
            QJsonObject reply = m_transport.replies.at(m_replies);
            reply.remove("id");
            entry.insert("reply", reply);
            m_replies = m_transport.replies.size();
        }

        // Each topic keeps only what changed since the event before it.
        QJsonObject events;
        for (; m_events < m_transport.events.size(); ++m_events) {
            QJsonObject event = m_transport.events.at(m_events);
            const QString topic = Transport::topic(event);
            const QJsonObject previous = m_last.value(topic);
            m_last.insert(topic, event);
            QJsonObject changed = changes(previous, event);
            if (changed.isEmpty())
                continue;
            QJsonArray list = events.value(topic).toArray();
            list.append(changed);
            events.insert(topic, list);
        }
        if (!events.isEmpty())
            entry.insert("events", events);

        QStringList requests;
        for (; m_requests < m_harness.sarvam.requests.size(); ++m_requests) {
            const FakeSarvam::Request &request = m_harness.sarvam.requests.at(m_requests);
            QJsonObject headers;
            for (auto it = request.headers.begin(); it != request.headers.end(); ++it) {
                const QByteArray &name = it.key();
                if (name == "content-length" || name == "connection" || name == "accept-encoding"
                    || name == "accept-language")
                    continue;
                headers.insert(QString::fromUtf8(name),
                               name == "x-client-timezone" ? QStringLiteral("<tz>") : QString::fromUtf8(it.value()));
            }
            QJsonObject sent{{"method", QString::fromUtf8(request.method)},
                             {"path", QString::fromUtf8(request.path)},
                             {"headers", headers}};
            const QJsonDocument body = QJsonDocument::fromJson(request.body);
            if (body.isObject())
                sent.insert("body", body.object());
            else if (!request.body.isEmpty())
                sent.insert("body", QString::fromUtf8(request.body));
            requests.append(QString::fromUtf8(compactJson(sent)));
        }
        // Requests sent at the same time arrive in either order.
        requests.sort();
        QJsonArray sorted;
        for (const QString &request : std::as_const(requests))
            sorted.append(QJsonDocument::fromJson(request.toUtf8()).object());
        if (!sorted.isEmpty())
            entry.insert("requests", sorted);

        const QJsonObject files = profileFiles(m_harness.dir.path());
        QJsonObject written = changes(m_files, files);
        for (const QString &name : m_files.keys())
            if (!files.contains(name))
                written.insert(name, "<removed>");
        m_files = files;
        if (!written.isEmpty())
            entry.insert("files", written);
        m_steps.append(entry);
    }

    static QJsonObject changes(const QJsonObject &before, const QJsonObject &after) {
        QJsonObject changed;
        for (auto it = after.begin(); it != after.end(); ++it) {
            const QJsonValue old = before.value(it.key());
            if (old == it.value())
                continue;
            if (it.key() == QLatin1String("state") && old.isObject() && it.value().isObject())
                changed.insert(it.key(), changes(old.toObject(), it.value().toObject()));
            else
                changed.insert(it.key(), it.value());
        }
        return changed;
    }

    DaemonHarness &m_harness;
    Transport m_transport;
    QHash<QString, QJsonObject> m_last;
    QJsonObject m_files;
    QJsonArray m_steps;
    qsizetype m_events = 0;
    qsizetype m_replies = 0;
    qsizetype m_requests = 0;
};

// Compares with tests/golden/<name>.json. KIVI_UPDATE_GOLDEN=<folder> writes
// the files there instead.
inline bool matchesGolden(const QString &name, const QJsonValue &actual, QString *problem) {
    const QByteArray text = QJsonDocument(actual.toArray()).toJson(QJsonDocument::Indented);
    const QString update = qEnvironmentVariable("KIVI_UPDATE_GOLDEN");
    if (!update.isEmpty())
        return QDir().mkpath(update) && write(update + "/" + name + ".json", text);
    QFile file(QStringLiteral(KIVI_TEST_DATA_DIR "/golden/") + name + ".json");
    if (!file.open(QIODevice::ReadOnly)) {
        *problem = "no golden file " + file.fileName();
        return false;
    }
    const QList<QByteArray> expected = file.readAll().split('\n');
    const QList<QByteArray> got = text.split('\n');
    for (qsizetype i = 0; i < qMax(expected.size(), got.size()); ++i) {
        if (i < expected.size() && i < got.size() && expected[i] == got[i])
            continue;
        QByteArray report = "differs from " + file.fileName().toUtf8() + " at line " + QByteArray::number(i + 1);
        for (qsizetype j = qMax<qsizetype>(0, i - 8); j < i + 8; ++j)
            report += "\n  " + (j < expected.size() ? expected[j] : QByteArray()) + "   |   "
                      + (j < got.size() ? got[j] : QByteArray());
        *problem = QString::fromUtf8(report);
        return false;
    }
    return true;
}

} // namespace support
