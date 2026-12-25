#include <QAccessible>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "ui/theme.h"

#include "support/rounded_compositor.h"

using kivi::ui::Theme;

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
        Theme theme(dir.path(), nullptr);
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
        Theme theme(dir.path(), nullptr);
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
        auto *google = item(root.data(), QStringLiteral("googleButton"));
        QCOMPARE(google->property("text").toString(), QStringLiteral("Opening Google\u2026"));
        QCOMPARE(textOf(root.data(), QStringLiteral("googleLabel")), QStringLiteral("Opening Google\u2026"));
        QAccessible::setActive(true);
        QAccessibleInterface *googleInterface = QAccessible::queryAccessibleInterface(google);
        QVERIFY(googleInterface);
        QCOMPARE(googleInterface->text(QAccessible::Name), QStringLiteral("Opening Google\u2026"));
        QVERIFY(!item(root.data(), QStringLiteral("googleButton"))->isEnabled());
        root->setProperty("googleState", QStringLiteral("stillOpen"));
        QVERIFY(item(root.data(), QStringLiteral("googlePending"))->isVisible());
        QCOMPARE(textOf(root.data(), QStringLiteral("googlePending")),
                 QStringLiteral("google sign-in is still open in another window \u2014 finish it there, or use your email below"));

        auto *code = item(root.data(), QStringLiteral("verificationCode"));
        QVERIFY(code);
        QCOMPARE(code->property("cells").toInt(), 6);
    }

    void signOutConfirmIsAPill() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignOutConfirm.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *button = item(root.data(), QStringLiteral("signOutButton"));
        QVERIFY(button);
        auto *fill = button->property("background").value<QQuickItem *>();
        QVERIFY(fill);
        QCOMPARE(fill->property("implicitHeight").toDouble(), 34.0);
        QCOMPARE(fill->property("radius").toDouble(), 17.0);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(button->property("text").toString(), QStringLiteral("Confirm sign out"));
        QCOMPARE(fill->property("implicitHeight").toDouble(), 34.0);
        QCOMPARE(fill->property("radius").toDouble(), 17.0);
    }

    void signOutArmsThenConfirms() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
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
        Theme theme(dir.path(), nullptr);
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

    void sendCodeAndLinkSubmitShowTheirBusyWords() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->setProperty("emailCodeMode", true);
        root->setProperty("busy", true);
        root->setProperty("busyWith", QStringLiteral("sendingCode"));
        QCOMPARE(textOf(root.data(), QStringLiteral("signInButton")), QStringLiteral("Working\u2026"));
        root->setProperty("step", QStringLiteral("linking"));
        root->setProperty("busyWith", QStringLiteral("sendingReset"));
        QCOMPARE(textOf(root.data(), QStringLiteral("linkButton")), QStringLiteral("Sending reset email\u2026"));
        QCOMPARE(textOf(root.data(), QStringLiteral("linkingForgot")), QStringLiteral("forgot or create new password"));
    }

    void clearsSecretsOnBackAndOnEachStep() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *password = item(root.data(), QStringLiteral("passwordField"));
        password->setProperty("text", QStringLiteral("secret"));
        password->setProperty("revealed", true);
        QVERIFY(QMetaObject::invokeMethod(item(root.data(), QStringLiteral("backButton")), "clicked"));
        QCOMPARE(password->property("text").toString(), QString());
        QCOMPARE(password->property("revealed").toBool(), false);

        root->setProperty("step", QStringLiteral("verification"));
        auto *code = item(root.data(), QStringLiteral("verificationCode"));
        auto *input = code->findChild<QQuickItem *>(QStringLiteral("codeInput"));
        QVERIFY(input);
        input->setProperty("text", QStringLiteral("123456"));
        code->setProperty("text", QStringLiteral("123456"));
        root->setProperty("step", QStringLiteral("recoveryNewPassword"));
        QCOMPARE(code->property("text").toString(), QString());
        QCOMPARE(input->property("text").toString(), QString());
        auto *created = item(root.data(), QStringLiteral("newPasswordField"));
        created->setProperty("text", QStringLiteral("Passw0rdX"));
        created->setProperty("revealed", true);
        item(root.data(), QStringLiteral("confirmPasswordField"))->setProperty("text", QStringLiteral("Passw0rdX"));
        root->setProperty("step", QStringLiteral("linking"));
        QCOMPARE(created->property("text").toString(), QString());
        QCOMPARE(created->property("revealed").toBool(), false);
        QCOMPARE(item(root.data(), QStringLiteral("confirmPasswordField"))->property("text").toString(), QString());

        auto *linkingPassword = item(root.data(), QStringLiteral("linkingPasswordField"));
        linkingPassword->setProperty("text", QStringLiteral("old-secret"));
        linkingPassword->setProperty("revealed", true);
        item(root.data(), QStringLiteral("linkingEmailField"))->setProperty("text", QStringLiteral("old@example.com"));
        root->setProperty("entry", 2);
        QCOMPARE(linkingPassword->property("text").toString(), QString());
        QCOMPARE(linkingPassword->property("revealed").toBool(), false);
        QCOMPARE(item(root.data(), QStringLiteral("linkingEmailField"))->property("text").toString(), QString());
    }

    void replacesADifferentLinkingAddressInTheInvariantFold() {
        struct RestoreLocale {
            QLocale previous = QLocale();
            ~RestoreLocale() { QLocale::setDefault(previous); }
        } restore;
        QLocale::setDefault(QLocale(QLocale::Turkish, QLocale::Turkey));
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->setProperty("step", QStringLiteral("linking"));
        root->setProperty("linkingEmail", QStringLiteral("OLD@EXAMPLE.COM"));
        QCOMPARE(item(root.data(), QStringLiteral("linkingEmailField"))->property("text").toString(),
                 QStringLiteral("old@example.com"));
        root->setProperty("linkingEmail", QStringLiteral("NICK@EXAMPLE.COM"));
        QCOMPARE(item(root.data(), QStringLiteral("linkingEmailField"))->property("text").toString(),
                 QStringLiteral("nick@example.com"));
        QVERIFY(textOf(root.data(), QStringLiteral("linkingHint")).contains(QStringLiteral("nick@example.com")));
        QVERIFY(!textOf(root.data(), QStringLiteral("linkingHint")).contains(QStringLiteral("n\u0131ck")));
    }

    void secondaryLinksAreInTheTabOrder() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        const QStringList names{QStringLiteral("backButton"), QStringLiteral("createToggle"),
                                QStringLiteral("forgotButton"), QStringLiteral("emailCodeToggle"),
                                QStringLiteral("resendVerification"), QStringLiteral("skipForNow"),
                                QStringLiteral("resendRecovery"), QStringLiteral("linkingForgot"),
                                QStringLiteral("supportLink")};
        root->setProperty("message", QStringLiteral("no"));
        root->setProperty("supportUrl", QStringLiteral("mailto:contact@heykivi.ai"));
        for (const QString &name : names) {
            QQuickItem *link = item(root.data(), name);
            QVERIFY2(link, qPrintable(name));
            QVERIFY2(link->property("activeFocusOnTab").toBool()
                         || link->property("focusPolicy").toInt() != int(Qt::NoFocus),
                     qPrintable(name));
        }
    }

    void focusesTheCodeWhenItsStepOpens() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *screen = qobject_cast<QQuickItem *>(root.data());
        QVERIFY(screen);
        QQuickWindow window;
        window.resize(1180, 760);
        screen->setParentItem(window.contentItem());
        screen->setWidth(1180);
        screen->setHeight(760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        root->setProperty("step", QStringLiteral("verification"));
        auto *input = item(root.data(), QStringLiteral("verificationCode"))->findChild<QQuickItem *>(QStringLiteral("codeInput"));
        QTRY_VERIFY(input->hasActiveFocus());
        root->setProperty("step", QStringLiteral("recoveryCode"));
        auto *recovery = item(root.data(), QStringLiteral("recoveryCode"))->findChild<QQuickItem *>(QStringLiteral("codeInput"));
        QTRY_VERIFY(recovery->hasActiveFocus());
        root->setProperty("step", QStringLiteral("emailCode"));
        auto *emailCode = item(root.data(), QStringLiteral("emailCodeBox"))->findChild<QQuickItem *>(QStringLiteral("codeInput"));
        QTRY_VERIFY(emailCode->hasActiveFocus());
    }

    void primaryButtonsKeepTheirHeightAndRadius() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        theme.setAppearance(QStringLiteral("light"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        const QStringList names{QStringLiteral("signInButton"), QStringLiteral("verifyEmailButton"),
                                QStringLiteral("setPasswordButton"), QStringLiteral("googleButton")};
        root->setProperty("step", QStringLiteral("verification"));
        for (const QString &name : names) {
            if (name == QLatin1String("verifyEmailButton"))
                root->setProperty("step", QStringLiteral("verification"));
            else if (name == QLatin1String("setPasswordButton"))
                root->setProperty("step", QStringLiteral("recoveryNewPassword"));
            else
                root->setProperty("step", QStringLiteral("signIn"));
            QQuickItem *button = item(root.data(), name);
            QVERIFY2(button, qPrintable(name));
            QCOMPARE(button->property("topInset").toInt(), 0);
            QCOMPARE(button->property("bottomInset").toInt(), 0);
            auto *fill = button->property("background").value<QQuickItem *>();
            QVERIFY2(fill, qPrintable(name));
            QTRY_COMPARE(fill->height(), 52.0);
            QCOMPARE(fill->property("radius").toDouble(), 26.0);
        }
    }

    void windowsCornersIgnoreTheDesktopRadius() {
        QTemporaryDir dir;
        support::RoundedCompositor compositor;
        Theme theme(dir.path(), &compositor);
        theme.setAppearance(QStringLiteral("light"));
        QTRY_COMPARE(theme.radius(), 14);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);

        QQmlComponent screen(&engine, QUrl(QStringLiteral("qrc:/signin/SignInScreen.qml")));
        QScopedPointer<QObject> root(screen.create());
        QVERIFY2(root, qPrintable(screen.errorString()));
        QCOMPARE(item(root.data(), QStringLiteral("authPaper"))->property("radius").toDouble(), 28.0);
        root->setProperty("partnerHeadline", QStringLiteral("A partner offer"));
        QCOMPARE(item(root.data(), QStringLiteral("partnerBanner"))->property("radius").toDouble(), 12.0);
        auto *google = item(root.data(), QStringLiteral("googleButton"))->property("background").value<QQuickItem *>();
        QVERIFY(google);
        QCOMPARE(google->property("radius").toDouble(), 26.0);

        QQmlComponent notice(&engine, QUrl(QStringLiteral("qrc:/signin/SignInRequiredNotice.qml")));
        QScopedPointer<QObject> required(notice.create());
        QVERIFY2(required, qPrintable(notice.errorString()));
        QCOMPARE(required->property("radius").toDouble(), 16.0);
        auto *again = item(required.data(), QStringLiteral("tryAgainButton"));
        QVERIFY(again);
        QCOMPARE(again->property("cornerRadius").toDouble(), 8.0);
        auto *quit = item(required.data(), QStringLiteral("quitKiviButton"));
        QVERIFY(quit);
        auto *ghost = quit->property("background").value<QQuickItem *>();
        QVERIFY(ghost);
        QCOMPARE(ghost->property("radius").toDouble(), 8.0);

        QQmlComponent confirm(&engine, QUrl(QStringLiteral("qrc:/signin/SignOutConfirm.qml")));
        QScopedPointer<QObject> signOut(confirm.create());
        QVERIFY2(signOut, qPrintable(confirm.errorString()));
        auto *fill = item(signOut.data(), QStringLiteral("signOutButton"))->property("background").value<QQuickItem *>();
        QVERIFY(fill);
        QCOMPARE(fill->property("radius").toDouble(), 17.0);

        const auto tipRadius = [](QObject *owner) {
            QObject *tip = owner ? owner->findChild<QObject *>(QStringLiteral("hintTip")) : nullptr;
            QObject *face = tip ? tip->property("background").value<QObject *>() : nullptr;
            return face ? face->property("radius").toDouble() : -1.0;
        };
        QCOMPARE(tipRadius(item(signOut.data(), QStringLiteral("signOutButton"))), 8.0);
        QCOMPARE(tipRadius(root.data()), 6.0);
    }

    void theSignInNoticeInksItsQuitButtonFromTheTheme() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        theme.setAppearance(QStringLiteral("dark"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent notice(&engine, QUrl(QStringLiteral("qrc:/signin/SignInRequiredNotice.qml")));
        QScopedPointer<QObject> required(notice.create());
        QVERIFY2(required, qPrintable(notice.errorString()));
        auto *quit = item(required.data(), QStringLiteral("quitKiviButton"));
        QVERIFY(quit);
        auto *label = quit->property("contentItem").value<QQuickItem *>();
        QVERIFY(label);
        QCOMPARE(label->property("color").value<QColor>(), theme.property("foreground").value<QColor>());
    }

    void signOutDisarmsBeforeConfirmAndOnAnOutsidePress() {
        QTemporaryDir dir;
        Theme theme(dir.path(), nullptr);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/signin/SignOutConfirm.qml")));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->setProperty("armMs", 60000);
        auto *screen = qobject_cast<QQuickItem *>(root.data());
        auto *button = item(root.data(), QStringLiteral("signOutButton"));
        QVERIFY(screen && button);
        QQuickWindow window;
        window.resize(640, 240);
        screen->setParentItem(window.contentItem());
        screen->setWidth(640);
        screen->setHeight(80);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        m_armedAtConfirm = true;
        connect(root.data(), SIGNAL(confirmed()), this, SLOT(noteArmed()));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(root->property("armed").toBool(), true);
        QVERIFY(root->property("outsideGuard").value<QObject *>());
        QSignalSpy confirmed(root.data(), SIGNAL(confirmed()));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(confirmed.size(), 1);
        QVERIFY(!m_armedAtConfirm);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(confirmed.size(), 1);
        QCOMPARE(root->property("armed").toBool(), true);

        button->forceActiveFocus();
        QTRY_VERIFY(button->hasActiveFocus());
        QQuickItem sink(window.contentItem());
        sink.setWidth(20);
        sink.setHeight(20);
        sink.forceActiveFocus();
        QTRY_VERIFY(!button->hasActiveFocus());
        QCOMPARE(root->property("armed").toBool(), false);

        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(root->property("armed").toBool(), true);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QTRY_COMPARE(root->property("armed").toBool(), false);
        disconnect(root.data(), SIGNAL(confirmed()), this, SLOT(noteArmed()));
    }

private:
    bool m_armedAtConfirm = true;

private slots:
    void noteArmed() {
        if (QObject *who = sender())
            m_armedAtConfirm = who->property("armed").toBool();
    }
};

QTEST_MAIN(SignInScreenTests)
#include "signin_screen_tests.moc"
