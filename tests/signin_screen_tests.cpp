#include <QSignalSpy>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>

#include "ui/theme.h"

namespace {

QQuickItem *item(QObject *root, const QString &name) {
    return root->findChild<QQuickItem *>(name);
}

QString textOf(QObject *root, const QString &name) {
    QQuickItem *child = item(root, name);
    return child ? child->property("text").toString() : QString();
}

} // namespace

class SignInScreenTests : public QObject {
    Q_OBJECT

private slots:
    void headingsFollowTheStep_data() {
        QTest::addColumn<QString>("step");
        QTest::addColumn<bool>("creating");
        QTest::addColumn<bool>("forLinking");
        QTest::addColumn<QString>("heading");
        QTest::addColumn<QString>("subtitle");
        QTest::newRow("sign in") << "signIn" << false << false << "Sign in to Kivi." << "";
        QTest::newRow("create") << "signIn" << true << false << "Create account." << "";
        QTest::newRow("verification") << "verification" << false << false << "check your mail." << "";
        QTest::newRow("reset") << "recoveryCode" << false << false << QStringLiteral("let\u2019s reset it.") << "";
        QTest::newRow("new password") << "recoveryNewPassword" << false << false << QStringLiteral("let\u2019s reset it.")
                                      << "set a new password";
        QTest::newRow("linking reset") << "recoveryNewPassword" << false << true << "one password, once."
                                        << "set a new password, then we'll link google";
        QTest::newRow("linking") << "linking" << false << false << "one password, once." << "link your google account";
    }

    void headingsFollowTheStep() {
        QFETCH(QString, step);
        QFETCH(bool, creating);
        QFETCH(bool, forLinking);
        QFETCH(QString, heading);
        QFETCH(QString, subtitle);
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->setProperty("step", step);
        root->setProperty("creating", creating);
        root->setProperty("forLinking", forLinking);
        QCOMPARE(textOf(root.data(), QStringLiteral("authHeading")), heading);
        QCOMPARE(textOf(root.data(), QStringLiteral("authSubtitle")), subtitle);
        QCOMPARE(item(root.data(), QStringLiteral("backButton"))->isVisible(), step != QLatin1String("signIn") || creating);
    }

    void busyLabelsAndGooglePending() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));

        QCOMPARE(textOf(root.data(), QStringLiteral("signInButton")), QStringLiteral("Sign in"));
        root->setProperty("busy", true);
        root->setProperty("busyWith", QStringLiteral("signingIn"));
        QCOMPARE(textOf(root.data(), QStringLiteral("signInButton")), QStringLiteral("Signing in\u2026"));
        root->setProperty("creating", true);
        root->setProperty("busyWith", QStringLiteral("creating"));
        QCOMPARE(textOf(root.data(), QStringLiteral("signInButton")), QStringLiteral("Creating account\u2026"));

        root->setProperty("creating", false);
        root->setProperty("busy", false);
        root->setProperty("googleState", QStringLiteral("opening"));
        QCOMPARE(item(root.data(), QStringLiteral("googleButton"))->property("text").toString(), QString());
        QVERIFY(!item(root.data(), QStringLiteral("googleButton"))->isEnabled());
        root->setProperty("googleState", QStringLiteral("stillOpen"));
        QVERIFY(item(root.data(), QStringLiteral("googlePending"))->isVisible());
        QCOMPARE(textOf(root.data(), QStringLiteral("googlePending")),
                 QStringLiteral("google sign-in is still open in another window \u2014 finish it there, or use your email below"));

        auto *code = item(root.data(), QStringLiteral("verificationCode"));
        QVERIFY(code);
        QCOMPARE(code->property("cells").toInt(), 6);
    }

    void signOutArmsThenConfirms() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignOutConfirm.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->setProperty("armMs", 40);
        auto *button = item(root.data(), QStringLiteral("signOutButton"));
        QVERIFY(button);
        QCOMPARE(button->property("text").toString(), QStringLiteral("Sign out"));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(button->property("text").toString(), QStringLiteral("Confirm sign out"));
        QTRY_COMPARE(root->property("armed").toBool(), false);
        QCOMPARE(button->property("text").toString(), QStringLiteral("Sign out"));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QSignalSpy confirmed(root.data(), SIGNAL(confirmed()));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(confirmed.size(), 1);
    }

    void requiredNoticeKeepsTheWindowsCopy() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInRequiredNotice.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QCOMPARE(textOf(root.data(), QStringLiteral("signInRequiredTitle")), QStringLiteral("Sign in required"));
        QVERIFY(textOf(root.data(), QStringLiteral("signInRequiredBody")).contains(QStringLiteral("Try again?")));
        QCOMPARE(textOf(root.data(), QStringLiteral("tryAgainButton")), QStringLiteral("Try again"));
        root->setProperty("lowercaseButtons", true);
        QCOMPARE(textOf(root.data(), QStringLiteral("tryAgainButton")), QStringLiteral("try again"));
        QCOMPARE(textOf(root.data(), QStringLiteral("quitKiviButton")), QStringLiteral("quit Kivi"));
    }
};

QTEST_MAIN(SignInScreenTests)
#include "signin_screen_tests.moc"
