#include "account/resource.h"

#include <QCoreApplication>
#include <QJsonArray>

namespace kivi::account {

Resource::~Resource() {
    dropQueue();
}

void Resource::dropQueue() {
    delete m_running.data();
    const QList<Entry> dropped = std::exchange(m_queue, {});
    for (const Entry &entry : dropped) {
        for (const Reply &reply : entry.replies) {
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [reply] {
                    reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Your account changed before Kivi finished this.")});
                },
                Qt::QueuedConnection);
        }
    }
}

Resource::Entry Resource::readEntry() {
    return {[this](const Finish &finish) { read(finish); }, {}, true};
}

void Resource::load(Reply reply) {
    const bool waiting = m_queue.size() > (m_running ? 1 : 0) && m_queue.last().isLoad;
    if (waiting) {
        if (reply)
            m_queue.last().replies.append(std::move(reply));
        return;
    }
    Entry entry = readEntry();
    if (reply)
        entry.replies.append(std::move(reply));
    push(std::move(entry));
}

void Resource::change(Job job, Reply reply) {
    push({std::move(job), {std::move(reply)}, false});
}

void Resource::push(Entry entry) {
    m_queue.append(std::move(entry));
    m_error = {};
    emit changed();
    startNext();
}

void Resource::startNext() {
    if (m_running || m_queue.isEmpty())
        return;
    m_running = new QObject(this);
    const QPointer<QObject> mine = m_running;
    m_queue.first().job([this, mine](const Outcome &outcome) {
        if (mine && mine == m_running)
            finish(outcome);
    });
}

void Resource::finish(const Outcome &outcome) {
    const Entry entry = m_queue.takeFirst();
    m_running->deleteLater();
    m_running = nullptr;
    if (outcome.ok)
        m_error = {};
    else if (!outcome.error.english().isEmpty())
        m_error = outcome.error;
    if (outcome.reload)
        m_queue.prepend(readEntry());
    const QPointer<Resource> alive = this;
    emit changed();
    for (const Reply &reply : entry.replies)
        reply(outcome.ok, outcome.result, outcome.error);
    if (alive)
        startNext();
}

void Resource::reset() {
    dropQueue();
    m_loaded = false;
    m_error = {};
    forget();
    emit changed();
}

void Resource::send(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
                    KiviApi::Callback callback) {
    m_api.send(method, path, body, m_running, std::move(callback));
}

Resource::Job Resource::request(
    const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
    std::function<Outcome(int, const QJsonObject &)> apply,
    std::function<Outcome(int, const QJsonObject &, const Message &)> refused) {
    return [this, method, path, body, apply = std::move(apply), refused = std::move(refused)](const Finish &finish) {
        send(method, path, body,
             [apply, refused, finish](bool ok, int status, const QJsonDocument &document, const Message &error) {
                 if (ok)
                     finish(apply(status, document.object()));
                 else if (refused)
                     finish(refused(status, document.object(), error));
                 else
                     finish({false, {}, error});
             });
    };
}

QJsonObject Resource::snapshot() const {
    QJsonObject event{{QStringLiteral("loaded"), loaded()},
                      {QStringLiteral("loading"), loading()},
                      {QStringLiteral("error"), m_error.english()}};
    if (!m_error.source.isEmpty()) {
        event.insert(QStringLiteral("errorSource"), QString::fromUtf8(m_error.source));
        event.insert(QStringLiteral("errorArgs"), QJsonArray::fromStringList(m_error.args));
    }
    addFields(event);
    return event;
}

} // namespace kivi::account
