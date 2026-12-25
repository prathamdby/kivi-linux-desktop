#include "ui/models/pendingdelete.h"

#include <QTimer>

#include <chrono>
#include <utility>

namespace kivi::ui {

PendingDelete::PendingDelete(const Kivi::Timings &timings, std::function<void(const QString &id)> commit,
                             QObject *parent)
    : QObject(parent), m_undoMs(timings.ui.undo), m_commit(std::move(commit)) {
}

PendingDelete::~PendingDelete() {
    commitWaiting();
}

void PendingDelete::remove(const QString &id, const QVariant &item) {
    for (const Waiting &held : m_waiting) {
        if (held.id == id)
            return;
    }
    m_committed.remove(id);
    auto watch = std::make_unique<QObject>();
    QTimer::singleShot(std::chrono::milliseconds{m_undoMs}, watch.get(), [this, id] { commitId(id); });
    m_waiting.push_back(Waiting{id, item, std::move(watch)});
}

std::optional<PendingDelete::Held> PendingDelete::undo(const QString &id) {
    if (m_waiting.empty())
        return std::nullopt;
    auto row = m_waiting.end();
    if (id.isEmpty())
        row = m_waiting.end() - 1;
    else {
        for (auto held = m_waiting.begin(); held != m_waiting.end(); ++held) {
            if (held->id != id)
                continue;
            row = held;
            break;
        }
        if (row == m_waiting.end())
            return std::nullopt;
    }
    Waiting held = std::move(*row);
    m_waiting.erase(row);
    return Held{std::move(held.id), std::move(held.item)};
}

void PendingDelete::leave() {
    commitWaiting();
}

void PendingDelete::close() {
    commitWaiting();
}

void PendingDelete::signOut() {
    commitWaiting();
}

void PendingDelete::commitWaiting() {
    std::vector<Waiting> waiting = std::move(m_waiting);
    m_waiting.clear();
    QStringList ids;
    ids.reserve(static_cast<qsizetype>(waiting.size()));
    for (const Waiting &held : waiting)
        ids.append(held.id);
    waiting.clear();
    commitIds(ids);
}

void PendingDelete::commitIds(const QStringList &ids) {
    // The callback may destroy this. Locals only from the call on.
    const auto commit = m_commit;
    QStringList due;
    for (const QString &id : ids) {
        if (m_committed.contains(id))
            continue;
        m_committed.insert(id);
        due.append(id);
    }
    for (const QString &id : due)
        commit(id);
}

void PendingDelete::commitId(const QString &id) {
    for (auto held = m_waiting.begin(); held != m_waiting.end(); ++held) {
        if (held->id != id)
            continue;
        // Still inside this watch's timer call, so destroy it after the call returns.
        QObject *watch = held->watch.release();
        m_waiting.erase(held);
        watch->deleteLater();
        commitIds({id});
        return;
    }
}

} // namespace kivi::ui
