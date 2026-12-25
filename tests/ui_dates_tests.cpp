#include <QCoreApplication>
#include <QTemporaryDir>
#include <QtTest>

#include "ui/models/dates.h"
#include "ui/translator.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;
using namespace support;

class UiDatesTests : public QObject {
    Q_OBJECT

private slots:
    void monthFirstFollowsTheLongDate() {
        const QLocale unitedStates(QLocale::English, QLocale::UnitedStates);
        const QLocale canada(QLocale::English, QLocale::Canada);
        const QLocale britain(QLocale::English, QLocale::UnitedKingdom);
        const QLocale india(QLocale::English, QLocale::India);
        const QLocale denmark(QLocale::Danish, QLocale::Denmark);
        const QLocale sweden(QLocale::Swedish, QLocale::Sweden);

        QVERIFY(monthFirst(unitedStates));
        QVERIFY(monthFirst(canada));
        QVERIFY(!monthFirst(britain));
        QVERIFY(!monthFirst(india));
        QVERIFY(!monthFirst(denmark));
        QVERIFY(!monthFirst(sweden));

        QVERIFY(canada.dateFormat(QLocale::ShortFormat).startsWith(u'y'));
        QVERIFY(canada.dateFormat(QLocale::LongFormat).contains(u"MMMM d"_s));
        QVERIFY(denmark.dateFormat(QLocale::LongFormat).contains(u"'den'"_s));
    }

    void clockUsesANarrowSpace() {
        const QString morning = clock(QTime(9, 5));
        QCOMPARE(morning, u"9:05\u202fAM"_s);
        QCOMPARE(clock(QTime(0, 0)), u"12:00\u202fAM"_s);
        QCOMPARE(clock(QTime(12, 0)), u"12:00\u202fPM"_s);
        QCOMPARE(clock(QTime(13, 5)), u"1:05\u202fPM"_s);
        QCOMPARE(clock(QTime(23, 7)), u"11:07\u202fPM"_s);
        QVERIFY(morning.contains(QChar(0x202f)));
        QVERIFY(!morning.contains(u' '));
    }

    void clockKeepsEnglishDayPeriods() {
        const QLocale previous = QLocale();
        QLocale::setDefault(QLocale(QLocale::Danish, QLocale::Denmark));
        QCOMPARE(clock(QTime(9, 5)), u"9:05\u202fAM"_s);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::Canada));
        QCOMPARE(clock(QTime(15, 0)), u"3:00\u202fPM"_s);
        QLocale::setDefault(previous);
    }

    void historyDayTitleNamesTodayAndYesterday() {
        const QLocale unitedStates(QLocale::English, QLocale::UnitedStates);
        const QDate today(2026, 12, 25);
        QCOMPARE(dayTitle(today, today, unitedStates), u"Today"_s);
        QCOMPARE(dayTitle(today.addDays(-1), today, unitedStates), u"Yesterday"_s);
        QCOMPARE(dayTitle(today.addDays(-2), today, unitedStates), u"Wednesday"_s);
        QCOMPARE(dayTitle(today.addDays(-6), today, unitedStates), u"Saturday"_s);
        QCOMPARE(dayTitle(today.addDays(-7), today, unitedStates), u"December 18"_s);
        QCOMPARE(dayTitle(today.addDays(-8), today, unitedStates), u"December 17"_s);
        QCOMPARE(dayTitle(QDate(2025, 12, 25), today, unitedStates), u"December 25, 2025"_s);
    }

    void historyDayTitleFollowsMonthFirst() {
        const QDate today(2026, 12, 25);
        const QLocale britain(QLocale::English, QLocale::UnitedKingdom);
        const QLocale india(QLocale::English, QLocale::India);
        const QLocale denmark(QLocale::Danish, QLocale::Denmark);
        const QLocale sweden(QLocale::Swedish, QLocale::Sweden);
        QCOMPARE(dayTitle(today.addDays(-8), today, britain), u"17 December"_s);
        QCOMPARE(dayTitle(QDate(2025, 12, 25), today, britain), u"25 December 2025"_s);
        QCOMPARE(dayTitle(today.addDays(-8), today, india), u"17 December"_s);
        QCOMPARE(dayTitle(today.addDays(-8), today, denmark), u"17 december"_s);
        QCOMPARE(dayTitle(QDate(2025, 12, 25), today, denmark), u"25 december 2025"_s);
        QCOMPARE(dayTitle(today.addDays(-2), today, denmark), u"onsdag"_s);
        QCOMPARE(dayTitle(today.addDays(-8), today, sweden), u"17 december"_s);

        const QLocale previous = QLocale();
        QLocale::setDefault(denmark);
        QCOMPARE(dayTitle(today.addDays(-8), today, QLocale(QLocale::English, QLocale::UnitedStates)),
                 u"December 17"_s);
        QLocale::setDefault(previous);
    }

    void rangeTitleFollowsTheWindowsPatterns() {
        const QDate today(2026, 12, 25);
        const QLocale unitedStates(QLocale::English, QLocale::UnitedStates);
        const QLocale britain(QLocale::English, QLocale::UnitedKingdom);
        QCOMPARE(rangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 3), today, unitedStates), u"Dec 3"_s);
        QCOMPARE(rangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), today, unitedStates), u"Dec 3 \u2013 7"_s);
        QCOMPARE(rangeTitle(QDate(2026, 11, 28), QDate(2026, 12, 3), today, unitedStates), u"Nov 28 \u2013 Dec 3"_s);
        QCOMPARE(rangeTitle(QDate(2025, 12, 3), QDate(2025, 12, 7), today, unitedStates),
                 u"Dec 3, 2025 \u2013 Dec 7, 2025"_s);
        QCOMPARE(rangeTitle(QDate(2026, 12, 28), QDate(2027, 1, 3), today, unitedStates),
                 u"Dec 28, 2026 \u2013 Jan 3, 2027"_s);
        QCOMPARE(rangeTitle(QDate(2026, 12, 7), QDate(2026, 12, 3), today, unitedStates), u"Dec 7 \u2013 3"_s);

        QCOMPARE(rangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), today, britain), u"3 \u2013 7 Dec"_s);
        QCOMPARE(rangeTitle(QDate(2026, 11, 28), QDate(2026, 12, 3), today, britain), u"28 Nov \u2013 3 Dec"_s);
        QCOMPARE(rangeTitle(QDate(2025, 12, 3), QDate(2025, 12, 7), today, britain), u"3 Dec 2025 \u2013 7 Dec 2025"_s);
        QCOMPARE(rangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), today, QLocale(QLocale::Danish, QLocale::Denmark)),
                 u"3 \u2013 7 dec."_s);
    }

    void recordDatesStayDayFirstInEnglish() {
        const QDate today(2026, 12, 25);
        const QLocale previous = QLocale();
        QLocale::setDefault(QLocale(QLocale::Danish, QLocale::Denmark));

        QCOMPARE(recordDay(today, today), u"Today"_s);
        QCOMPARE(recordDay(today.addDays(-1), today), u"Yesterday"_s);
        QCOMPARE(recordDay(today.addDays(-2), today), u"Wednesday"_s);
        QCOMPARE(recordDay(today.addDays(-6), today), u"Saturday"_s);
        QCOMPARE(recordDay(today.addDays(-7), today), u"18 December"_s);
        QCOMPARE(recordDay(QDate(2025, 12, 25), today), u"25 December 2025"_s);

        const QDateTime morning(today, QTime(9, 5));
        QCOMPARE(recordRowTime(morning, morning), u"9:05\u202fAM"_s);
        QCOMPARE(recordRowTime(morning.addDays(-1), morning), u"Yesterday"_s);
        QCOMPARE(recordRowTime(morning.addDays(1), morning), u"26 Dec"_s);
        QCOMPARE(recordRowTime(QDateTime(QDate(2026, 9, 3), QTime(9, 0)), QDateTime(QDate(2026, 1, 1), QTime(12, 0))),
                 u"3 Sept"_s);
        QCOMPARE(recordRowTime(QDateTime(QDate(2027, 1, 2), QTime(8, 0)), morning), u"2 Jan"_s);

        QVERIFY(recordRowTimeTip(morning, morning).isNull());
        QCOMPARE(recordRowTimeTip(morning.addDays(-1), morning), u"Yesterday, 9:05\u202fAM"_s);
        QCOMPARE(recordRowTimeTip(morning.addDays(1), morning), u"26 Dec, 9:05\u202fAM"_s);
        QLocale::setDefault(previous);
    }

    void danishCatalogTranslatesHistoryDays() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "da\n"));
        QVERIFY(write(dir.path() + "/da.json", R"({"Today": "I dag", "Yesterday": "I går", "AM": "AM", "PM": "PM"})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCoreApplication::installTranslator(&translator);

        const QDate today(2026, 12, 25);
        const QLocale unitedStates(QLocale::English, QLocale::UnitedStates);
        QCOMPARE(dayTitle(today, today, unitedStates), u"I dag"_s);
        QCOMPARE(recordDay(today.addDays(-1), today), u"I går"_s);
        QCOMPARE(clock(QTime(9, 5)), u"9:05\u202fAM"_s);
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_GUILESS_MAIN(UiDatesTests)
#include "ui_dates_tests.moc"
