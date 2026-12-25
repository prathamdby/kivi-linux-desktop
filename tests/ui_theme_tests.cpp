// Kivi's palette, and rounding taken from a compositor the test supplies.

#include <QColor>
#include <QFile>
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

#include "desktop/compositor/compositor.h"
#include "ui/kivi_theme.h"

#include "support/fake_desktop.h"
#include "support/files.h"

using namespace support;

namespace {

double contrastRatio(const QColor &a, const QColor &b) {
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
    };
    const double left = luminance(a);
    const double right = luminance(b);
    return (qMax(left, right) + 0.05) / (qMin(left, right) + 0.05);
}

class FakeCompositor : public kivi::desktop::Compositor {
public:
    QString focusedOutput() override { return {}; }
    int cornerRadius() override { return m_radius; }
    void setRadius(int radius) {
        if (radius == m_radius)
            return;
        m_radius = radius;
        emit cornerRadiusChanged();
    }

private:
    int m_radius = 0;
};

} // namespace

class UiThemeTests : public QObject {
    Q_OBJECT

private slots:
    void themeFallsBack() {
        QTemporaryDir dir;
        kivi::ui::Theme theme(dir.path(), nullptr);
        QCOMPARE(theme.accent(), QColor("#BBD987"));
        QCOMPARE(theme.accentForeground(), QColor("#06070E"));
        QCOMPARE(theme.background(), QColor("#0C0E0C"));
        QCOMPARE(theme.foreground(), QColor("#E9E7DD"));
        QCOMPARE(theme.colors().value("sideBackground").value<QColor>(), QColor("#000000"));
        QCOMPARE(theme.colors().value("stateListening").value<QColor>(), QColor("#F8A86C"));
        QCOMPARE(theme.displayFont(), QStringLiteral("Space Grotesk SemiBold"));
        QCOMPARE(theme.readingFont(), QStringLiteral("Kivi Reading"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.appearance(), QStringLiteral("system"));
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        kivi::ui::Theme theme(dir.path(), nullptr);
        QCOMPARE(theme.accent(), QColor("#3F6220"));
        QCOMPARE(theme.accentForeground(), QColor("#FFFFFF"));
        QCOMPARE(theme.background(), QColor("#F6F3EA"));
        QCOMPARE(theme.foreground(), QColor("#20241F"));
        QCOMPARE(theme.colors().value("sideBackground").value<QColor>(), QColor("#F0ECE1"));
        QCOMPARE(theme.colors().value("sideRowSelected").value<QColor>(), QColor("#E2DCCF"));
        QCOMPARE(theme.colors().value("accentText").value<QColor>(), QColor("#254922"));
        QCOMPARE(theme.colors().value("accentWash").value<QColor>(), QColor("#E3EFD2"));
        QCOMPARE(theme.colors().value("danger").value<QColor>(), QColor("#B23A22"));
        QVERIFY(theme.light());
        QVERIFY(contrastRatio(theme.colors().value("accentText").value<QColor>(),
                              theme.colors().value("accentWash").value<QColor>())
                >= 4.5);

        const auto verifyPalette = [&](const QVariantMap &palette) {
            const auto color = [&](const char *key) { return palette.value(key).value<QColor>(); };
            QVERIFY(contrastRatio(color("foreground"), color("background")) >= 7.0);
            QVERIFY(contrastRatio(color("accent"), color("background")) >= 4.5);
            QVERIFY(contrastRatio(color("accentForeground"), color("accent")) >= 4.5);
            QVERIFY(contrastRatio(color("accentText"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("muted"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("muted"), color("sideRowSelected")) >= 4.5);
            QVERIFY(contrastRatio(color("danger"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("sideText"), color("sideBackground")) >= 7.0);
            QVERIFY(contrastRatio(color("sideSecondary"), color("sideBackground")) >= 4.5);
            QVERIFY(contrastRatio(color("border1"), color("surface1")) >= 1.25);
        };
        verifyPalette(theme.colors());

        theme.setAppearance(QStringLiteral("dark"));
        QCOMPARE(theme.appearance(), QStringLiteral("dark"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.background(), QColor("#0C0E0C"));
        verifyPalette(theme.colors());
        theme.setAppearance(QStringLiteral("light"));
        QVERIFY(theme.light());
        theme.setAppearance(QStringLiteral("bogus"));
        QCOMPARE(theme.appearance(), QStringLiteral("system"));
        QVERIFY(theme.light());
    }

    void radiusFollowsTheCompositor() {
        QTemporaryDir dir;
        FakeCompositor compositor;
        compositor.setRadius(6);
        kivi::ui::Theme theme(dir.path(), &compositor);
        QCOMPARE(theme.radius(), 6);
        QSignalSpy changed(&theme, &kivi::ui::Theme::changed);
        compositor.setRadius(9);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(theme.radius(), 9);
    }

    void nullCompositorDoesNotAskHyprland() {
        QTemporaryDir dir, hypr;
        ScopedEnv signature("HYPRLAND_INSTANCE_SIGNATURE", "test-signature");
        ScopedEnv runtime("XDG_RUNTIME_DIR", hypr.path().toUtf8());
        QVERIFY(QFile::exists(fakeHyprctl(hypr.path())));
        ScopedEnv path("PATH", (hypr.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        kivi::ui::Theme theme(dir.path(), nullptr);
        QTest::qWait(200);
        QCOMPARE(lines(hypr.filePath("calls")), 0);
        QCOMPARE(theme.radius(), 0);
    }
};

QTEST_MAIN(UiThemeTests)
#include "ui_theme_tests.moc"
