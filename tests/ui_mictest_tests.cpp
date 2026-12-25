// The microphone test.

#include "ui/models/microphonetest.h"

#include <QSignalSpy>
#include <QtTest>

#include <limits>
#include <memory>

using namespace Qt::StringLiterals;

namespace {

Kivi::Timings shortTimings() {
    Kivi::Timings timings;
    timings.audio.micTestPacket = 40;
    timings.audio.micTestRetry = 800;
    timings.audio.micTestPoll = 10;
    return timings;
}

// Like the real capture: starting closes what is open first, and only an open one finishes.
class FakeCapture : public AudioCapture {
public:
    void start(const QString &device) override {
        stop();
        ++starts;
        lastDevice = device;
        if (failOnStart) {
            emit error(startError);
            return;
        }
        running = true;
    }

    void stop() override {
        if (!running)
            return;
        ++stops;
        running = false;
        emit finished();
    }

    int starts = 0;
    int stops = 0;
    bool running = false;
    bool failOnStart = false;
    QString startError;
    QString lastDevice;
};

const QString kReady = u"Microphone ready. Speak to test; nothing is sent or saved."_s;
const QString kStartFailed = u"Couldn't start microphone capture. Check your sound settings or choose another "
                             "microphone, then try again."_s;

} // namespace

class UiMictestTests : public QObject {
    Q_OBJECT

private slots:
    void micTestBecomesReadyAndMeters() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        QSignalSpy changed(&test, &kivi::ui::MicrophoneTest::changed);
        test.start(u"usb"_s);
        QVERIFY(test.testing());
        QCOMPARE(test.state(), u"starting"_s);
        QCOMPARE(test.notice(), u"Getting your microphone ready… nothing is sent or saved."_s);
        QVERIFY(!test.noticeFailed());
        QVERIFY(!test.meterVisible());
        QCOMPARE(capture.lastDevice, u"usb"_s);
        QVERIFY(changed.count() > 0);
        emit capture.chunk(QByteArray(2, '\0'));
        QCOMPARE(test.state(), u"live"_s);
        QCOMPARE(test.notice(), u"Microphone ready. Speak to test; nothing is sent or saved."_s);
        QVERIFY(test.meterVisible());
        emit capture.levelChanged(0.001);
        QCOMPARE(test.meterFraction(), 0.03);
        emit capture.levelChanged(0);
        QCOMPARE(test.meterFraction(), 0.0);
        QCOMPARE(kivi::ui::MicrophoneTest::meterFractionFor(2.0), 1.0);
        QCOMPARE(kivi::ui::MicrophoneTest::meterFractionFor(std::numeric_limits<double>::quiet_NaN()), 0.0);
        test.toggle(u"usb"_s);
        QVERIFY(!test.testing());
        QVERIFY(!test.meterVisible());
        QCOMPARE(capture.stops, 1);
        QCOMPARE(test.notice(), u"Microphone ready. Speak to test; nothing is sent or saved."_s);
    }

    void micTestRetriesOnceThenGivesUp() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.start(u"usb"_s);
        QTRY_COMPARE(test.notice(), u"The microphone is taking longer to respond. Trying once more…"_s);
        QCOMPARE(test.state(), u"retrying"_s);
        QVERIFY(!test.noticeFailed());
        QTRY_COMPARE(capture.starts, 2);
        QCOMPARE(capture.lastDevice, u"usb"_s);
        QTRY_COMPARE(test.notice(), u"The microphone didn't send audio. Check its connection or choose another "
                                    "microphone, then try again."_s);
        QVERIFY(!test.testing());
        QVERIFY(test.noticeFailed());
        QVERIFY(!test.meterVisible());
    }

    void micTestReportsStoppedAudioAndStartFailure() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.start(u"usb"_s);
        emit capture.chunk(QByteArray(2, '\0'));
        QCOMPARE(test.state(), u"live"_s);
        QTRY_COMPARE(test.notice(), u"The microphone stopped sending audio. Reconnect it or choose another "
                                    "microphone, then try again."_s);
        QVERIFY(test.noticeFailed());
        QVERIFY(!test.testing());

        capture.failOnStart = true;
        test.start(u"usb"_s);
        QVERIFY(!test.testing());
        QVERIFY(test.noticeFailed());
        QCOMPARE(test.notice(), u"Couldn't start microphone capture. Check your sound settings or choose another "
                                 "microphone, then try again."_s);

        capture.startError = u"Microphone muted"_s;
        test.start(u"usb"_s);
        QCOMPARE(test.notice(), u"Microphone muted"_s);
        QVERIFY(test.noticeFailed());
    }

    void sessionLockStopsAndBlocksStart() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.setAccessAvailable(false);
        test.start(u"usb"_s);
        QVERIFY(!test.testing());
        QCOMPARE(capture.starts, 0);
        test.setAccessAvailable(true);
        test.start(u"usb"_s);
        emit capture.chunk(QByteArray(2, '\0'));
        QVERIFY(test.testing());
        test.setAccessAvailable(false);
        QVERIFY(test.testing());
        test.setSessionLocked(true);
        QVERIFY(!test.testing());
        test.start(u"usb"_s);
        QVERIFY(!test.testing());
        test.setSessionLocked(false);
        test.setAccessAvailable(true);
        test.toggle(u"other"_s);
        QVERIFY(test.testing());
        QCOMPARE(capture.lastDevice, u"other"_s);
    }

    void aCaptureLeftOpenDoesNotEndTheNewTest() {
        FakeCapture capture;
        capture.start(u"usb"_s);
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.start(u"usb"_s);
        QVERIFY(test.testing());
        QVERIFY(capture.running);
        test.stop();
        QVERIFY(!capture.running);
    }

    void deletingARunningTestClosesTheMicrophone() {
        FakeCapture capture;
        auto test = std::make_unique<kivi::ui::MicrophoneTest>(capture, shortTimings());
        test->start(u"usb"_s);
        test.reset();
        QCOMPARE(capture.stops, 1);
        QVERIFY(!capture.running);
    }

    void stoppingWhileItStartsLeavesTheMicrophoneClosed() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        connect(&test, &kivi::ui::MicrophoneTest::changed, this, [&test] { test.stop(); });
        test.start(u"usb"_s);
        QVERIFY(!test.testing());
        QVERIFY(!capture.running);
    }

    void aListenerMayDeleteTheTestAtAnyChange() {
        for (int fatal = 1; fatal <= 3; ++fatal) {
            FakeCapture capture;
            auto *test = new kivi::ui::MicrophoneTest(capture, shortTimings());
            const QPointer<kivi::ui::MicrophoneTest> alive(test);
            int changes = 0;
            connect(test, &kivi::ui::MicrophoneTest::changed, this, [&changes, fatal, test] {
                if (++changes == fatal)
                    delete test;
            });
            test->start(u"usb"_s);
            QTRY_VERIFY(!alive);
            QVERIFY(!capture.running);
        }
    }

    void theSecondAttemptCanStillSucceedOrFail() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.start(u"usb"_s);
        QTRY_COMPARE(test.state(), u"retrying"_s);
        emit capture.chunk(QByteArray(2, '\0'));
        emit capture.error(u"late"_s);
        emit capture.finished();
        QCOMPARE(test.state(), u"retrying"_s);
        QTRY_COMPARE(capture.starts, 2);
        emit capture.chunk(QByteArray(2, '\0'));
        QCOMPARE(test.state(), u"live"_s);
        QCOMPARE(test.notice(), kReady);

        test.stop();
        test.start(u"usb"_s);
        QTRY_COMPARE(test.state(), u"retrying"_s);
        capture.failOnStart = true;
        QTRY_VERIFY(!test.testing());
        QCOMPARE(test.notice(), kStartFailed);
        QVERIFY(test.noticeFailed());
    }

    void captureEndingByItselfFailsTheTest() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.start(u"usb"_s);
        emit capture.finished();
        QVERIFY(!test.testing());
        QCOMPARE(test.notice(), kStartFailed);
    }

    void namesTheDefaultWhenTheChosenMicrophoneIsGone_data() {
        QTest::addColumn<QString>("chosen");
        QTest::addColumn<QString>("systemDefault");
        QTest::addColumn<QString>("notice");
        QTest::newRow("gone") << u"gone"_s << u"USB Microphone"_s
                              << u"Testing the system default (USB Microphone)"_s;
        QTest::newRow("gone, default unknown") << u"gone"_s << QString() << u"Testing the system default"_s;
        QTest::newRow("present") << u"usb"_s << u"USB Microphone"_s << kReady;
        QTest::newRow("none chosen") << QString() << u"USB Microphone"_s << kReady;
    }

    void namesTheDefaultWhenTheChosenMicrophoneIsGone() {
        QFETCH(QString, chosen);
        QFETCH(QString, systemDefault);
        QFETCH(QString, notice);
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.setDevices({{u"usb"_s, u"USB Microphone"_s}}, systemDefault);
        test.start(chosen);
        emit capture.chunk(QByteArray(2, '\0'));
        QCOMPARE(test.notice(), notice);
    }

    void unpluggingTheChosenMicrophoneRewordsALiveTest() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.setDevices({{u"usb"_s, u"USB Microphone"_s}});
        test.start(u"usb"_s);
        emit capture.chunk(QByteArray(2, '\0'));
        QCOMPARE(test.notice(), kReady);
        test.setDevices({{u"web"_s, u"Webcam"_s}});
        QCOMPARE(test.notice(), u"Testing the system default"_s);
    }

    void choosingAnotherMicrophoneRestartsARunningTest() {
        FakeCapture capture;
        kivi::ui::MicrophoneTest test(capture, shortTimings());
        test.restartForSelection(u"usb"_s);
        QCOMPARE(capture.starts, 0);
        test.start(u"usb"_s);
        test.restartForSelection(u"web"_s);
        QVERIFY(test.testing());
        QCOMPARE(capture.starts, 2);
        QCOMPARE(capture.lastDevice, u"web"_s);
        test.setDevices({});
        test.restartForSelection(u"web"_s);
        QVERIFY(!test.testing());
        QCOMPARE(capture.starts, 2);
    }
};

QTEST_GUILESS_MAIN(UiMictestTests)
#include "ui_mictest_tests.moc"
