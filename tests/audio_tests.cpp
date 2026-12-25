// Muffling, playback, microphones, cues and levels.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QQuickStyle>
#include <QLibrary>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <cmath>
#include <csignal>

#include "audio/audio.h"
#include "audio/cues.h"
#include "audio/muffle_dsp.h"
#include "audio/playback.h"
#include "audio/devices.h"

#include <QFileInfo>

#include "support/fake_servers.h"
#include "support/files.h"

using namespace support;

class AudioTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void audioDevicePickerParsing() {
        const QByteArray sources = R"([
            {"name": "alsa_output.usb.monitor", "description": "Monitor of USB Audio",
             "monitor_source": "alsa_output.usb"},
            {"name": "alsa_input.usb.mic", "description": "USB Microphone", "monitor_source": ""},
            {"name": "alsa_input.builtin", "description": "", "monitor_source": ""},
            {"name": "alsa_input.usb.mic", "description": "Duplicate", "monitor_source": ""}
        ])";
        const QList<AudioInputDevice> devices = parsePactlSourcesJson(sources);
        QCOMPARE(devices.size(), 2);
        QCOMPARE(devices.at(0).name, QStringLiteral("alsa_input.usb.mic"));
        QCOMPARE(devices.at(0).description, QStringLiteral("USB Microphone"));
        QCOMPARE(devices.at(1).name, QStringLiteral("alsa_input.builtin"));
        QVERIFY(devices.at(1).description.isEmpty());
        QVERIFY(parsePactlSourcesJson("not json").isEmpty());
    }

    void slowPactlDoesNotBlock() {
        QTemporaryDir dir;
        QVERIFY(writeExecutable(dir.path() + QStringLiteral("/pactl"),
                                "#!/bin/bash\n"
                                "sleep 0.4\n"
                                "if [[ $1 == -f ]]; then echo '[{\"name\":\"usb\",\"description\":\"USB mic\"}]'; fi\n"
                                "exit 0\n"));
        ScopedEnv path("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QObject context;
        std::optional<QList<AudioInputDevice>> result;
        bool called = false;
        QElapsedTimer timer;
        timer.start();
        listAudioInputDevices(&context, [&](std::optional<QList<AudioInputDevice>> devices) {
            called = true;
            result = std::move(devices);
        });
        QVERIFY(timer.elapsed() < 50);
        QVERIFY(!called);
        QTRY_VERIFY_WITH_TIMEOUT(called, 2000);
        QVERIFY(result.has_value());
        QCOMPARE(result->size(), 1);
        QCOMPARE(result->at(0).name, QStringLiteral("usb"));
    }

    void destroyedContextDropsTheDeviceList() {
        QTemporaryDir dir;
        const QString pidPath = dir.path() + QStringLiteral("/pid");
        QVERIFY(writeExecutable(dir.path() + QStringLiteral("/pactl"),
                                "#!/bin/bash\n"
                                "echo $$ > '" + pidPath.toUtf8() + "'\n"
                                "exec sleep 30\n"));
        ScopedEnv path("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        auto *context = new QObject;
        bool called = false;
        listAudioInputDevices(context, [&](std::optional<QList<AudioInputDevice>>) { called = true; });
        const auto readPid = [&] {
            QFile file(pidPath);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed().toLongLong() : 0;
        };
        qint64 pid = 0;
        QTRY_VERIFY_WITH_TIMEOUT((pid = readPid()) > 0, 2000);
        delete context;
        QTRY_VERIFY(::kill(pid, 0) == -1);
        QVERIFY(!called);
    }

    void muffleDspBehavior() {
        constexpr int kRate = 48000;
        constexpr int kFrames = kRate;
        QVector<float> input(kFrames);
        for (int i = 0; i < kFrames; ++i)
            input[i] = 0.25f * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / kRate);

        Kivi::MuffleDsp::Processor bypass(kRate);
        QVector<float> outL(kFrames);
        QVector<float> outR(kFrames);
        bypass.process(input.constData(), input.constData(), outL.data(), outR.data(), kFrames);
        QVERIFY(outL == input);
        QVERIFY(bypass.isBypassed());

        const auto measure = [&](double frequency, bool active) -> double {
            QVector<float> sine(kFrames);
            QVector<float> left(kFrames);
            QVector<float> right(kFrames);
            for (int i = 0; i < kFrames; ++i)
                sine[i] = 0.25f * std::sin(2.0 * 3.14159265358979323846 * frequency * i / kRate);
            Kivi::MuffleDsp::Processor processor(kRate);
            if (active)
                processor.trigger();
            for (int offset = 0; offset < kFrames; offset += 128)
                processor.process(sine.constData() + offset, sine.constData() + offset,
                                  left.data() + offset, right.data() + offset, 128);
            double sum = 0.0;
            double peak = 0.0;
            const int start = kFrames - kRate / 4;
            for (int i = start; i < kFrames; ++i) {
                if (!std::isfinite(left.at(i)) || peak > 1.0 || std::abs(left.at(i)) > 1.0)
                    return -999.0;
                peak = std::max(peak, std::abs(static_cast<double>(left.at(i))));
                sum += static_cast<double>(left.at(i)) * left.at(i);
            }
            const double inputRms = 0.25 / std::sqrt(2.0);
            const double outputRms = std::sqrt(sum / (kFrames - start));
            return 20.0 * std::log10(std::max(outputRms, 1e-9) / inputRms);
        };

        const double bassGain = measure(90.0, true);
        const double midGain = measure(1000.0, true);
        const double trebleGain = measure(8000.0, true);
        QVERIFY2(bassGain > -11.0 && bassGain < -4.0, qPrintable(QString::number(bassGain)));
        QVERIFY2(midGain < -40.0, qPrintable(QString::number(midGain)));
        QVERIFY2(trebleGain < -80.0, qPrintable(QString::number(trebleGain)));
        QVERIFY2(bassGain - midGain > 30.0, qPrintable(QString::number(bassGain - midGain)));

        Kivi::MuffleDsp::Processor ramp(kRate);
        ramp.trigger();
        QVector<float> rampIn(kRate, 0.2f);
        QVector<float> rampL(128);
        QVector<float> rampR(128);
        ramp.process(rampIn.constData(), rampIn.constData(), rampL.data(), rampR.data(), 128);
        QVERIFY2(std::abs(rampL.at(0) - 0.2f) < 0.002f,
                 qPrintable(QString::number(rampL.at(0))));
        ramp.release();
        QVector<float> releaseIn(kRate, 0.1f);
        QVector<float> releaseL(kRate);
        QVector<float> releaseR(kRate);
        ramp.process(releaseIn.constData(), releaseIn.constData(), releaseL.data(), releaseR.data(),
                     kRate / 10);
        QVERIFY(!ramp.isBypassed());
        ramp.process(releaseIn.constData() + kRate / 10, releaseIn.constData() + kRate / 10,
                     releaseL.data() + kRate / 10, releaseR.data() + kRate / 10,
                     kRate - kRate / 10);
        QVERIFY(ramp.isBypassed());
        QVERIFY2(std::abs(releaseL.at(kRate - 1) - 0.1f) < 0.001f,
                 qPrintable(QString::number(releaseL.at(kRate - 1))));
    }

    void muffleSinkParser() {
        const QByteArray sinks =
            "61 alsa_output.earpods PipeWire s24le 2ch 48000Hz RUNNING\n"
            "176 superwhisper_muffle PipeWire float32le 2ch 48000Hz SUSPENDED\n";
        const QHash<int, QString> names = Kivi::parseSinkNames(sinks);
        QCOMPARE(names.value(61), QStringLiteral("alsa_output.earpods"));
        QCOMPARE(names.value(176), QStringLiteral("superwhisper_muffle"));

        const QByteArray inputs =
            "Sink Input #7467\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tVolume: front-left: 65536 / 100% / 0.00 dB,   front-right: 32768 / 50% / -6.02 dB\n"
            "\tProperties:\n"
            "\t\tapplication.name = \"Brave\"\n"
            "\t\tmedia.name = \"Playback\"\n"
            "\t\tnode.name = \"Brave\"\n"
            "\n"
            "Sink Input #7247\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tProperties:\n"
            "\t\tmedia.role = \"event\"\n"
            "\t\tmedia.name = \"kivi\"\n"
            "\t\tnode.name = \"kivi\"\n"
            "\n"
            "Sink Input #177\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tProperties:\n"
            "\t\tnode.name = \"superwhisper_muffle_output\"\n"
            "\t\tnode.link-group = \"superwhisper-muffle\"\n"
            "\n"
            "Sink Input #900\n"
            "\tSink: 61\n"
            "\tCorked: yes\n"
            "\tMute: no\n"
            "\tProperties:\n"
            "\t\tapplication.name = \"Spotify\"\n";
        const QVector<Kivi::SinkInputInfo> parsed = Kivi::parseSinkInputs(inputs);
        QCOMPARE(parsed.size(), 4);
        QCOMPARE(parsed.at(0).id, 7467);
        QCOMPARE(parsed.at(0).sinkId, 61);
        QCOMPARE(parsed.at(0).channelVolumes.size(), 2);
        QCOMPARE(parsed.at(0).channelVolumes.at(0), 65536);
        QCOMPARE(parsed.at(0).channelVolumes.at(1), 32768);
        QVERIFY(Kivi::isEligibleBackgroundStream(parsed.at(0), 1234));
        QVERIFY(!Kivi::isEligibleBackgroundStream(parsed.at(1), 1234));
        QVERIFY(!Kivi::isEligibleBackgroundStream(parsed.at(2), 1234));
        QVERIFY(!Kivi::isEligibleBackgroundStream(parsed.at(3), 1234));
        for (const char *mode : {"keepPlaying", "lower", "mute", "pause", "muffle"}) {
            QCOMPARE(Kivi::playbackModeKey(Kivi::playbackModeFromString(QString::fromLatin1(mode))),
                     QString::fromLatin1(mode));
        }
        QCOMPARE(Kivi::playbackModeKey(Kivi::playbackModeFromString(QStringLiteral("bogus"))),
                 QStringLiteral("keepPlaying"));
    }

    void mufflePluginDescriptor() {
        const QString path = QCoreApplication::applicationDirPath()
                             + QStringLiteral("/libkivi_muffle.so");
        QVERIFY2(QFileInfo::exists(path), qPrintable(path));
        QLibrary library(path);
        QVERIFY2(library.load(), qPrintable(library.errorString()));
        using DescriptorFn = const void *(*)(unsigned long);
        auto descriptor = reinterpret_cast<DescriptorFn>(library.resolve("ladspa_descriptor"));
        QVERIFY(descriptor);
        QVERIFY(descriptor(0));
        QVERIFY(!descriptor(1));
    }

    void playbackControllerModes() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fakeBin = dir.path() + QStringLiteral("/bin");
        QVERIFY(QDir().mkpath(fakeBin));
        const QString logPath = dir.path() + QStringLiteral("/pactl.log");
        const QString fakePactl = fakeBin + QStringLiteral("/pactl");
        QVERIFY(write(fakePactl, QByteArrayLiteral(
            "#!/bin/sh\n"
            "echo \"$*\" >> \"$KIVI_FAKE_PACTL_LOG\"\n"
            "case \"$*\" in\n"
            "  'list sink-inputs')\n"
            "    cat <<'EOF'\n"
            "Sink Input #7467\n"
            "\tSink: 61\n"
            "\tCorked: no\n"
            "\tMute: no\n"
            "\tVolume: front-left: 32768 / 50% / -6.02 dB,   front-right: 32768 / 50% / -6.02 dB\n"
            "\tProperties:\n"
            "\t\tapplication.name = \"Brave\"\n"
            "\t\tmedia.name = \"Playback\"\n"
            "\t\tnode.name = \"Brave\"\n"
            "EOF\n"
            "    ;;\n"
            "  'list sinks short')\n"
            "    printf '61\\talsa_output.earpods\\tPipeWire\\ts16le\\tRUNNING\\n176\\tkivi_muffle\\tPipeWire\\tfloat32le\\tRUNNING\\n'\n"
            "    ;;\n"
            "  'get-default-sink') echo alsa_output.earpods ;;\n"
            "esac\n"
            "exit 0\n")));
        QVERIFY(QFile::setPermissions(fakePactl, QFile::ReadOwner | QFile::WriteOwner
                                                   | QFile::ExeOwner));
        const QString fakePipewire = fakeBin + QStringLiteral("/pipewire");
        QVERIFY(write(fakePipewire, QByteArrayLiteral("#!/bin/sh\nexec sleep 30\n")));
        QVERIFY(QFile::setPermissions(fakePipewire, QFile::ReadOwner | QFile::WriteOwner
                                                      | QFile::ExeOwner));

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldRuntime = qgetenv("KIVI_RUNTIME_DIR");
        const QByteArray oldLog = qgetenv("KIVI_FAKE_PACTL_LOG");
        struct Guard {
            QByteArray path;
            QByteArray runtime;
            QByteArray log;
            ~Guard() {
                qputenv("PATH", path);
                qputenv("KIVI_RUNTIME_DIR", runtime);
                qputenv("KIVI_FAKE_PACTL_LOG", log);
            }
        } guard{oldPath, oldRuntime, oldLog};
        qputenv("PATH", fakeBin.toUtf8() + ':' + oldPath);
        qputenv("KIVI_RUNTIME_DIR", dir.path().toUtf8() + "/run");
        qputenv("KIVI_FAKE_PACTL_LOG", logPath.toUtf8());

        const auto log = [&] {
            QFile file(logPath);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const auto clearLog = [&] {
            QFile file(logPath);
            if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                file.write(QByteArray());
        };
        const auto waitForLog = [&](const QByteArray &needle) {
            QTRY_VERIFY_WITH_TIMEOUT(log().contains(needle), 2500);
        };

        Kivi::PlaybackController controller;
        controller.setMode(Kivi::PlaybackMode::Muffle);
        waitForLog("move-sink-input 7467 kivi_muffle");
        QVERIFY(controller.mode() == Kivi::PlaybackMode::Muffle);
        clearLog();
        controller.setMode(Kivi::PlaybackMode::KeepPlaying);
        waitForLog("move-sink-input 7467 alsa_output.earpods");

        clearLog();
        controller.setMode(Kivi::PlaybackMode::Lower);
        controller.setDictating(true);
        waitForLog("set-sink-input-volume 7467 9830 9830");
        clearLog();
        controller.setDictating(false);
        waitForLog("set-sink-input-volume 7467 32768 32768");

        clearLog();
        controller.setMode(Kivi::PlaybackMode::Mute);
        controller.setDictating(true);
        waitForLog("set-sink-input-mute 7467 1");
        clearLog();
        controller.setDictating(false);
        waitForLog("set-sink-input-mute 7467 0");
    }

    void audioLevelCuesAndPillGeometry() {
        QCOMPARE(audioLevelFromPcm16(QByteArray(), 0.4), 0.4);
        const QByteArray silence(1600, '\0');
        QCOMPARE(audioLevelFromPcm16(silence, 0.0), 0.0);

        QByteArray loud;
        loud.resize(1600);
        for (int i = 0; i < 800; ++i) {
            loud[i * 2] = static_cast<char>(0xFF);
            loud[i * 2 + 1] = static_cast<char>(0x7F);
        }
        const double first = audioLevelFromPcm16(loud, 0.0);
        QVERIFY(qAbs(first - 0.3) < 0.001);
        const double second = audioLevelFromPcm16(loud, first);
        QVERIFY(qAbs(second - 0.51) < 0.001);

        QCOMPARE(CuePlayer::assetUrl(CuePlayer::Cue::Start), QUrl(QStringLiteral("qrc:/sounds/start.wav")));
        QCOMPARE(CuePlayer::assetUrl(CuePlayer::Cue::Stop), QUrl(QStringLiteral("qrc:/sounds/stop.wav")));
        QVERIFY(QFile::exists(QStringLiteral(":/sounds/start.wav")));
        QVERIFY(QFile::exists(QStringLiteral(":/sounds/stop.wav")));
        QVERIFY(QFile::exists(QStringLiteral(":/sounds/complete.wav")));
        QCOMPARE(CuePlayer::volume(CuePlayer::Cue::Start), 1.0);
        QCOMPARE(CuePlayer::volume(CuePlayer::Cue::Error), 0.2);
        CuePlayer player;
        player.setEnabled(false);
        QVERIFY(!player.enabled());
        player.play(CuePlayer::Cue::Start);
        player.setEnabled(true);
        QVERIFY(player.enabled());
    }
};

QTEST_MAIN(AudioTests)
#include "audio_tests.moc"
