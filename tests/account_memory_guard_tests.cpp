#include "account/memory_guard.h"

#include <QtTest>

class MemoryGuardTests : public QObject {
    Q_OBJECT

private slots:
    void readOnlyForgetIsRefused() {
        const Message refused = kivi::account::refuseReadOnlyForget(true);
        QCOMPARE(refused.english(), QString::fromUtf8("Your team shares this term. You can’t change it here."));
        QVERIFY(kivi::account::refuseReadOnlyForget(false).isEmpty());
    }
};

QTEST_GUILESS_MAIN(MemoryGuardTests)
#include "account_memory_guard_tests.moc"
