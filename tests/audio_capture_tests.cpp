// The microphone, with a stand-in for parec.

#include "audio/audio.h"
#include "audio/downmix.h"
#include "support/files.h"

#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

using namespace support;
using kivi::audio::mixToMono;
using kivi::audio::ParecLog;

namespace {

QByteArray pcm(const QList<int> &samples) {
    QByteArray bytes(samples.size() * 2, Qt::Uninitialized);
    for (qsizetype i = 0; i < samples.size(); ++i)
        qToLittleEndian(static_cast<qint16>(samples.at(i)), bytes.data() + i * 2);
    return bytes;
}

QByteArray usingChannels(int channels) {
    return "Using sample spec 's16le " + QByteArray::number(channels) + "ch 16000Hz', channel map 'aux0'.\n";
}

const QByteArray kOpening =
    "Opening a recording stream with sample specification 's16le 2ch 16000Hz' and channel map 'front-left,front-right'.\n"
    "Connection established.\n"
    "Stream successfully created.\n"
    "Buffer metrics: maxlength=4194312, fragsize=1272\n";
const QByteArray kRunning = "Time: 0.043 sec; Latency: 2618 usec.        \r";

// A capture whose parec is the given script. `say` and `send` print a file of
// the test's folder to stderr and stdout.
class Microphone {
public:
    explicit Microphone(const QByteArray &script) : capture(nullptr, timings) {
        timings.audio.captureFormat = 150;
        ready = QDir().mkpath(dir.path() + "/bin")
                && writeExecutable(dir.path() + "/bin/parec",
                                   "#!/bin/sh\ncd '" + dir.path().toUtf8()
                                       + "'\necho \"$*\" > arguments\nsay() { cat \"$1\" >&2; }\nsend() { cat \"$1\"; }\n"
                                       + script + "\n");
        QObject::connect(&capture, &AudioCapture::chunk, &capture, [this](const QByteArray &sound) { heard += sound; });
        QObject::connect(&capture, &AudioCapture::levelChanged, &capture, [this](double now) { level = now; });
        QObject::connect(&capture, &AudioCapture::error, &capture, [this](const QString &why) { errors << why; });
    }

    bool file(const QString &name, const QByteArray &bytes) const { return write(dir.path() + "/" + name, bytes); }

    QTemporaryDir dir;
    ScopedEnv path{"PATH", (dir.path() + "/bin:").toUtf8() + qgetenv("PATH")};
    Kivi::Timings timings;
    bool ready = false;
    QByteArray heard;
    double level = 0;
    QStringList errors;
    ParecAudioCapture capture;
};

const QString kUnknownFormat =
    "Kivi could not tell how many channels your microphone has. Choose another microphone in Settings.";

} // namespace

class AudioCaptureTests : public QObject {
    Q_OBJECT

private slots:
    void channelsAreAddedAndClamped_data() {
        QTest::addColumn<int>("channels");
        QTest::addColumn<QByteArray>("frames");
        QTest::addColumn<QByteArray>("mono");
        QTest::newRow("mono") << 1 << pcm({1, -2, 32767, -32768}) << pcm({1, -2, 32767, -32768});
        QTest::newRow("stereo") << 2 << pcm({100, 100, -5, 3}) << pcm({200, -2});
        QTest::newRow("one of six") << 6 << pcm({0, 0, 0, 700, 0, 0, 0, 0, 0, -700, 0, 0}) << pcm({700, -700});
        QTest::newRow("too loud") << 2 << pcm({30000, 30000, -30000, -30000}) << pcm({32767, -32768});
        QTest::newRow("clamped once, at the end") << 3 << pcm({30000, 30000, -30000}) << pcm({30000});
        QTest::newRow("nothing") << 6 << QByteArray() << QByteArray();
    }

    void channelsAreAddedAndClamped() {
        QFETCH(int, channels);
        QFETCH(QByteArray, frames);
        QTEST(mixToMono(frames, channels), "mono");
    }

    void aMessageMayArriveInPieces() {
        ParecLog log;
        log.read(kOpening + "Using sample spec 's16le 1");
        QVERIFY(!log.channels());
        log.read("2ch 16000Hz', channel map 'aux0'.\n");
        QCOMPARE(log.channels(), 12);
        log.read("Stream error: No such ");
        log.read("entity");
        QCOMPARE(log.problem(), "Stream error: No such entity");
    }

    void theRequestedFormatIsNotTheChannelCount() {
        ParecLog log;
        log.read(kOpening);
        QVERIFY(!log.channels());
        QCOMPARE(log.problem(), "");
    }

    void aMonoSourceIsUnchanged() {
        QByteArray sound(64000, Qt::Uninitialized);
        for (qsizetype i = 0; i < sound.size(); ++i)
            sound[i] = static_cast<char>(i * 31 + i / 256);
        Microphone mic("say messages; send sound; exec sleep 10");
        QVERIFY(mic.ready && mic.file("messages", kOpening + usingChannels(1)) && mic.file("sound", sound));
        mic.capture.start({});
        QTRY_COMPARE(mic.heard.size(), sound.size());
        QCOMPARE(mic.heard, sound);
        mic.capture.stop();
        QCOMPARE(mic.errors, QStringList());
    }

    void everyInputIsHeard() {
        Microphone mic("say messages; send sound; exec sleep 10");
        QVERIFY(mic.ready && mic.file("messages", kOpening + usingChannels(6))
                && mic.file("sound", pcm({0, 0, 9000, 0, 0, 0, 0, 0, 0, 0, 0, -9000})));
        mic.capture.start("alsa_input.interface");
        QTRY_COMPARE(mic.heard, pcm({9000, -9000}));
        QCOMPARE(mic.level, audioLevelFromPcm16(pcm({9000, -9000}), 0));
        QFile started(mic.dir.path() + "/arguments");
        QVERIFY(started.open(QIODevice::ReadOnly));
        const QByteArray arguments = started.readAll();
        for (const char *wanted : {"--fix-channels", "--rate=16000", "--format=s16le", "--device=alsa_input.interface"})
            QVERIFY2(arguments.contains(wanted), wanted);
    }

    void soundWaitsForTheChannelCount() {
        Microphone mic("send first; while [ ! -e go ]; do sleep 0.01; done; say messages; send second; exec sleep 10");
        mic.timings.audio.captureFormat = 5000;
        QVERIFY(mic.ready && mic.file("messages", kOpening + usingChannels(2)) && mic.file("first", pcm({1, 2, 3, 4}))
                && mic.file("second", pcm({5, 6})));
        mic.capture.start({});
        QTest::qWait(100);
        QCOMPARE(mic.heard, QByteArray());
        QVERIFY(mic.file("go", {}));
        QTRY_COMPARE(mic.heard, pcm({3, 7, 11}));
        QCOMPARE(mic.errors, QStringList());
    }

    void soundWithoutAChannelCountIsRefused_data() {
        QTest::addColumn<QByteArray>("script");
        QTest::addColumn<bool>("stopped");
        QTest::newRow("still recording") << QByteArray("send sound; exec sleep 10") << false;
        QTest::newRow("ended by itself") << QByteArray("send sound") << false;
        QTest::newRow("stopped") << QByteArray("send sound; touch sent; exec sleep 10") << true;
    }

    void soundWithoutAChannelCountIsRefused() {
        QFETCH(QByteArray, script);
        QFETCH(bool, stopped);
        Microphone mic(script);
        if (stopped)
            mic.timings.audio.captureFormat = 5000;
        QVERIFY(mic.ready && mic.file("sound", pcm({1, 2, 3, 4})));
        mic.capture.start({});
        if (stopped) {
            QTRY_VERIFY(QFile::exists(mic.dir.path() + "/sent"));
            mic.capture.stop();
        }
        QTRY_COMPARE(mic.errors, QStringList{kUnknownFormat});
        mic.capture.stop();
        QCOMPARE(mic.errors.size(), 1);
        QCOMPARE(mic.heard, QByteArray());
    }

    void theChannelCountDoesNotDependOnTheLanguage() {
        const ScopedEnv language("LC_ALL", "ru_RU.UTF-8");
        Microphone mic("if [ \"$LC_ALL\" = C ]; then say english; else say russian; fi; send sound; exec sleep 10");
        QVERIFY(mic.ready && mic.file("english", usingChannels(2))
                && mic.file("russian", "Используется формат s16le 2-канальный 16000 Гц\n")
                && mic.file("sound", pcm({1, 2})));
        mic.capture.start({});
        QTRY_COMPARE(mic.heard, pcm({3}));
    }

    void theChannelCountDoesNotDependOnLogSettings() {
        const ScopedEnv place("PULSE_LOG_META", "1");
        const ScopedEnv amount("PULSE_LOG", "4");
        Microphone mic("if env | grep -q PULSE_LOG; then say prefixed; else say plain; fi; send sound; exec sleep 10");
        QVERIFY(mic.ready && mic.file("plain", usingChannels(2))
                && mic.file("prefixed", "[parec][pacat.c:300 stream_state_callback()] " + usingChannels(2))
                && mic.file("sound", pcm({1, 2})));
        mic.capture.start({});
        QTRY_COMPARE(mic.heard, pcm({3}));
    }

    void aFailureAfterSoundKeepsTheSound() {
        Microphone mic("say messages; send sound; echo 'Stream error: Connection terminated' >&2; exit 1");
        QVERIFY(mic.ready && mic.file("messages", kOpening + usingChannels(2)) && mic.file("sound", pcm({9000, 9000})));
        mic.capture.start({});
        QTRY_COMPARE(mic.errors, QStringList{"Stream error: Connection terminated"});
        QCOMPARE(mic.heard, pcm({18000}));
    }

    void aFailureShowsOnlyTheRealReason_data() {
        QTest::addColumn<QByteArray>("messages");
        QTest::addColumn<QString>("reason");
        QTest::newRow("no such microphone")
            << kOpening + "Stream error: No such entity\n" << "Stream error: No such entity";
        QTest::newRow("server gone, long into a take")
            << kOpening + usingChannels(1) + kRunning.repeated(500) + "Connection failure: Connection terminated\n"
                   + kRunning.repeated(500)
            << "Connection failure: Connection terminated";
        QTest::newRow("no server")
            << QByteArray("Connection failure: Connection refused\npa_context_connect() failed: Connection refused\n")
            << "Connection failure: Connection refused\npa_context_connect() failed: Connection refused";
        QTest::newRow("no reason given")
            << kOpening + usingChannels(1) + kRunning << "Microphone capture stopped unexpectedly.";
    }

    void aFailureShowsOnlyTheRealReason() {
        QFETCH(QByteArray, messages);
        QFETCH(QString, reason);
        Microphone mic("say messages; exit 1");
        QVERIFY(mic.ready && mic.file("messages", messages));
        mic.capture.start({});
        QTRY_COMPARE(mic.errors, QStringList{reason});
    }

    void aFrameMayArriveInPieces() {
        Microphone mic("say messages; send head; while [ ! -e go ]; do sleep 0.01; done; send tail; exec sleep 10");
        const QByteArray sound = pcm({1, 10, 100, 2, 20, 200, 3, 30, 300});
        QVERIFY(mic.ready && mic.file("messages", usingChannels(3)) && mic.file("head", sound.first(9))
                && mic.file("tail", sound.sliced(9)));
        mic.capture.start({});
        QTRY_COMPARE(mic.heard, pcm({111}));
        QVERIFY(mic.file("go", {}));
        QTRY_COMPARE(mic.heard, pcm({111, 222, 333}));
    }

    void aNewTakeForgetsTheLastOne() {
        Microphone mic("if [ -e again ]; then say mono; else say stereo; fi; send sound; exec sleep 10");
        QVERIFY(mic.ready && mic.file("stereo", usingChannels(2)) && mic.file("mono", usingChannels(1))
                && mic.file("sound", pcm({1, 2, 3})));
        mic.capture.start({});
        QTRY_COMPARE(mic.heard, pcm({3}));
        QVERIFY(mic.file("again", {}));
        mic.heard.clear();
        mic.capture.start({});
        QTRY_COMPARE(mic.heard, pcm({1, 2, 3}));
    }
};

QTEST_GUILESS_MAIN(AudioCaptureTests)
#include "audio_capture_tests.moc"
