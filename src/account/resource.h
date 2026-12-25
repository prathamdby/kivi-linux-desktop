#pragma once

#include "account/kivi_api.h"

#include <QList>
#include <QPointer>

namespace kivi::account {

// One thing the account keeps on the server, mirrored here. Its requests run
// one at a time in the order they were asked for, so a slow read can't undo a
// later save, and every Reply is called exactly once: with the server's answer,
// or with "the account changed" when this object goes away first.
class Resource : public QObject {
    Q_OBJECT

public:
    explicit Resource(KiviApi &api) : m_api(api) {}
    ~Resource() override;

    // Joins a read that is still waiting its turn.
    void load(Reply reply = {});
    // Forgets what was read, answering whatever is waiting.
    void reset();

    bool loaded() const { return m_loaded; }
    bool loading() const { return !m_queue.isEmpty(); }
    // Whether it was read or is being read, so a successor should read it too.
    bool wanted() const { return loaded() || loading(); }
    const Message &error() const { return m_error; }
    // The payload of this resource's event.
    QJsonObject snapshot() const;

signals:
    void changed();

protected:
    struct Outcome {
        bool ok = false;
        QJsonObject result;
        Message error;
        // Read again before anything else that is waiting.
        bool reload = false;
    };
    using Finish = std::function<void(const Outcome &)>;
    using Job = std::function<void(const Finish &)>;

    // Queues a change the person asked for.
    void change(Job job, Reply reply);
    // A request belonging to the job that is running.
    void send(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
              KiviApi::Callback callback);
    // The usual job: one request, whose answer `apply` puts in place.
    Job request(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
                std::function<Outcome(int status, const QJsonObject &response)> apply,
                std::function<Outcome(int status, const QJsonObject &response, const Message &error)> refused = {});
    void markLoaded() { m_loaded = true; }

    virtual void read(const Finish &finish) = 0;
    virtual void addFields(QJsonObject &event) const = 0;
    virtual void forget() = 0;

private:
    struct Entry {
        Job job;
        QList<Reply> replies;
        bool isLoad = false;
    };

    Entry readEntry();
    void push(Entry entry);
    void startNext();
    void finish(const Outcome &outcome);
    void dropQueue();

    KiviApi &m_api;
    QList<Entry> m_queue;
    // Owns the running job's requests.
    QPointer<QObject> m_running;
    Message m_error;
    bool m_loaded = false;
};

} // namespace kivi::account
