#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QVariant>

#include <memory>

namespace kivi::desktop {

struct CallReply {
    bool ok = false;
    bool timedOut = false;
    QVariantList args;
};

int leftMs(const QElapsedTimer &clock, int budgetMs);
int callTimeout(int remaining);

// The AT-SPI bus, opened once and reused. A connect that outruns its budget is
// abandoned, because libdbus Hello cannot be timed out any other way.
class AtspiBus {
public:
    AtspiBus();
    ~AtspiBus();

    void start(const QElapsedTimer &clock);
    bool open(int budgetMs);
    CallReply call(const QString &service, const QString &path, const QString &interface, const QString &method,
                   const QVariantList &arguments, int remaining);

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace kivi::desktop
