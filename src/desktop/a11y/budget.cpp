#include "desktop/a11y/budget.h"

namespace kivi::desktop {

Budget::Budget(AtspiBus &bus, int budgetMs) : m_bus(bus), m_budgetMs(qMax(0, budgetMs)) {
    m_clock.start();
    m_bus.start(m_clock);
    m_open = m_bus.open(m_budgetMs);
}

CallReply Budget::call(const Ref &ref, const QString &interface, const QString &method,
                       const QVariantList &arguments) {
    if (m_timedOut || left() <= 0)
        return {};
    CallReply reply = m_bus.call(ref.service, ref.path, interface, method, arguments, left());
    if (reply.timedOut)
        m_timedOut = true;
    return reply;
}

CallReply Budget::call(const QString &service, const QString &path, const QString &interface, const QString &method,
                       const QVariantList &arguments) {
    return call(Ref{service, path}, interface, method, arguments);
}

QString property(Budget &budget, const Ref &ref, const QString &interface, const QString &name) {
    const CallReply reply = budget.call(ref, kProperties, QStringLiteral("Get"), {interface, name});
    return first(reply).toString();
}

std::optional<int> numberProperty(Budget &budget, const Ref &ref, const QString &interface, const QString &name) {
    bool ok = false;
    const int number = property(budget, ref, interface, name).toInt(&ok);
    return ok ? std::optional<int>(number) : std::nullopt;
}

QList<Ref> children(Budget &budget, const Ref &ref) {
    const CallReply countReply = budget.call(ref, kProperties, QStringLiteral("Get"),
                                             {kAccessible, QStringLiteral("ChildCount")});
    if (budget.timedOut())
        return {};
    bool countOk = false;
    const int count = first(countReply).toInt(&countOk);
    if (!countOk || count <= 0)
        return {};
    const CallReply reply = budget.call(ref, kAccessible, QStringLiteral("GetChildren"));
    return childrenOf(first(reply), ref.service);
}

QList<uint> states(Budget &budget, const Ref &ref) {
    return statesOf(first(budget.call(ref, kAccessible, QStringLiteral("GetState"))));
}

QList<Ref> directChildren(Budget &budget, const Ref &ref) {
    const CallReply reply = budget.call(ref, kAccessible, QStringLiteral("GetChildren"));
    return childrenOf(first(reply), ref.service);
}

qint64 processId(Budget &budget, const QString &service) {
    if (service.isEmpty() || budget.timedOut())
        return 0;
    const CallReply reply = budget.call(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                        QStringLiteral("org.freedesktop.DBus"),
                                        QStringLiteral("GetConnectionUnixProcessID"), {service});
    if (!reply.ok || reply.args.isEmpty())
        return 0;
    return reply.args.constFirst().toLongLong();
}

QString roleOf(Budget &budget, const Ref &ref) {
    // Some toolkits name a password field like any other text box; only the number tells.
    if (first(budget.call(ref, kAccessible, QStringLiteral("GetRole"))).toUInt() == kRolePasswordText)
        return QStringLiteral("password text");
    const CallReply reply = budget.call(ref, kAccessible, QStringLiteral("GetRoleName"));
    return reply.ok ? first(reply).toString().trimmed() : QString();
}

QString readText(Budget &budget, const Ref &ref, int start, int end) {
    if (end <= start)
        return QString();
    const CallReply reply = budget.call(ref, kText, QStringLiteral("GetText"), {start, end});
    if (!reply.ok)
        return QString();
    return first(reply).toString();
}

QString valueNumber(Budget &budget, const Ref &ref) {
    const CallReply reply = budget.call(ref, kProperties, QStringLiteral("Get"),
                                        {kValue, QStringLiteral("CurrentValue")});
    if (!reply.ok)
        return {};
    bool ok = false;
    const double number = first(reply).toDouble(&ok);
    return ok ? QString::number(number, 'g', 15) : QString();
}

} // namespace kivi::desktop
