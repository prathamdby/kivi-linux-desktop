#pragma once

#include "core/timings.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace kivi::ui {

// A removed row, held until undo or until the undo time runs out.
class PendingDelete : public QObject {
    Q_OBJECT

public:
    struct Held {
        QString id;
        QVariant item;
    };

    explicit PendingDelete(const Kivi::Timings &timings, std::function<void(const QString &id)> commit,
                           QObject *parent = nullptr);
    ~PendingDelete() override;

    void remove(const QString &id, const QVariant &item);
    std::optional<Held> undo(const QString &id = {});
    void leave();
    void close();
    void signOut();

private:
    struct Waiting {
        QString id;
        QVariant item;
        std::unique_ptr<QObject> watch;
    };

    void commitWaiting();
    void commitIds(const QStringList &ids);
    void commitId(const QString &id);

    int m_undoMs = 0;
    std::function<void(const QString &id)> m_commit;
    std::vector<Waiting> m_waiting;
    QSet<QString> m_committed;
};

} // namespace kivi::ui
