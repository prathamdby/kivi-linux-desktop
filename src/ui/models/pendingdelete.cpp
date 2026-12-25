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
    commitAll();
}

void PendingDelete::remove(const QString &id, const QVariant &item) {
    for (const Waiting &held : m_waiting) {
        if (held.id == id)
            return;
    }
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

void PendingDelete::commitAll() {
    // The callback may destroy this, so only locals are used from the first call on.
    const std::vector<Waiting> waiting = std::exchange(m_waiting, {});
    const auto commit = m_commit;
    for (const Waiting &held : waiting)
        commit(held.id);
}

void PendingDelete::commitId(const QString &id) {
    for (auto held = m_waiting.begin(); held != m_waiting.end(); ++held) {
        if (held->id != id)
            continue;
        // Still inside this watch's timer call, so destroy it after the call returns.
        held->watch.release()->deleteLater();
        m_waiting.erase(held);
        // The callback may destroy this.
        const auto commit = m_commit;
        commit(id);
        return;
    }
}

} // namespace kivi::ui
