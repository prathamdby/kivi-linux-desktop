#pragma once

#include "desktop/a11y/decode.h"

#include <QElapsedTimer>
#include <QList>
#include <QString>

namespace kivi::desktop {

// Time left for one accessibility read. A timed-out call ends the read.
class Budget {
public:
    Budget(AtspiBus &bus, int budgetMs);
    explicit operator bool() const { return m_open; }
    bool timedOut() const { return m_timedOut; }
    int left() const { return leftMs(m_clock, m_budgetMs); }
    CallReply call(const Ref &ref, const QString &interface, const QString &method,
                   const QVariantList &arguments = {});
    CallReply call(const QString &service, const QString &path, const QString &interface, const QString &method,
                   const QVariantList &arguments = {});

private:
    AtspiBus &m_bus;
    QElapsedTimer m_clock;
    int m_budgetMs = 0;
    bool m_open = false;
    bool m_timedOut = false;
};

QString property(Budget &budget, const Ref &ref, const QString &interface, const QString &name);
std::optional<int> numberProperty(Budget &budget, const Ref &ref, const QString &interface, const QString &name);
QList<Ref> children(Budget &budget, const Ref &ref);
QList<Ref> directChildren(Budget &budget, const Ref &ref);
QList<uint> states(Budget &budget, const Ref &ref);
QString roleOf(Budget &budget, const Ref &ref);
qint64 processId(Budget &budget, const QString &service);
QString readText(Budget &budget, const Ref &ref, int start, int end);
QString valueNumber(Budget &budget, const Ref &ref);

} // namespace kivi::desktop
