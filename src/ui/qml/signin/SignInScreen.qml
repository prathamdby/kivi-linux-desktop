import QtQuick
import QtQuick.Controls
import ".."
import "Corners.js" as Corners

Item {
    id: screen

    property string step: "signIn"
    property bool creating: false
    property bool emailCodeMode: false
    property bool busy: false
    property string busyWith: ""
    property string googleState: "idle"
    property string message: ""
    property string messageKind: ""
    property string supportUrl: ""
    property string sentTo: ""
    property string linkingEmail: ""
    property bool forLinking: false
    property bool resetConflict: false
    property int resendSeconds: 0
    property int entry: 0
    property bool sessionExpired: false
    property bool welcomeAvailable: false
    property string partnerHeadline: ""
    property string partnerSubtext: ""
    property var requirements: ({"length": false, "number": false, "mixed": false, "valid": false, "help": ""})

    signal toggledMode()
    signal toggledEmailCode()
    signal googleRequested()
    signal submitted(string name, string email, string password)
    signal codeSubmitted(string code)
    signal resendRequested()
    signal forgotPasswordRequested(string email)
    signal newPasswordSubmitted(string password, string confirmation)
    signal linkRequested(string email, string password)
    signal forgotLinkingPasswordRequested(string email)
    signal backRequested()
    signal passwordEdited(string password)
    signal supportRequested(string url)

    implicitWidth: 1180
    implicitHeight: 760

    readonly property bool backShown: !(step === "signIn" && !creating && !welcomeAvailable)
    readonly property string heading: {
        if (step === "verification")
            return qsTr("check your mail.")
        if (step === "linking" || ((step === "recoveryCode" || step === "recoveryNewPassword") && forLinking))
            return qsTr("one password, once.")
        if (step === "recoveryCode" || step === "recoveryNewPassword")
            return qsTr("let’s reset it.")
        return creating ? qsTr("Create account.") : qsTr("Sign in to Kivi.")
    }
    readonly property string subtitle: {
        if (step === "recoveryNewPassword")
            return forLinking ? qsTr("set a new password, then we'll link google") : qsTr("set a new password")
        if (step === "linking")
            return qsTr("link your google account")
        return ""
    }

    function signInLabel() {
        if (busy && emailCodeMode && busyWith === "sendingCode")
            return qsTr("Working…")
        if (busy && busyWith === "creating")
            return qsTr("Creating account…")
        if (busy && busyWith === "signingIn")
            return qsTr("Signing in…")
        if (busy && busyWith === "sendingReset")
            return qsTr("Sending reset email…")
        if (creating)
            return qsTr("Create account")
        if (emailCodeMode)
            return qsTr("Send code")
        return qsTr("Sign in")
    }

    function foldAddress(value) {
        return value.trim().toLocaleLowerCase(Qt.locale("en_US"))
    }

    function clearTypedSecrets() {
        passwordField.text = ""
        passwordField.revealed = false
        newPassword.text = ""
        newPassword.revealed = false
        confirmPassword.text = ""
        confirmPassword.revealed = false
        linkingPassword.text = ""
        linkingPassword.revealed = false
        linkingEmailField.text = ""
        verificationCode.clear()
        recoveryCode.clear()
        emailCodeBox.clear()
    }

    function applyLinkingEmail() {
        const next = foldAddress(linkingEmail)
        if (next !== "" && foldAddress(linkingEmailField.text) !== next)
            linkingEmailField.text = next
    }

    function focusCode() {
        Qt.callLater(function() {
            if (step === "verification")
                verificationCode.focusEntry()
            else if (step === "recoveryCode")
                recoveryCode.focusEntry()
            else if (step === "emailCode")
                emailCodeBox.focusEntry()
        })
    }

    function recoveryPasswordLabel() {
        if (busy && busyWith === "saving")
            return qsTr("saving password…")
        if (busy && busyWith === "sendingReset")
            return qsTr("Sending reset email…")
        if (resetConflict)
            return qsTr("request a fresh reset email and try again")
        if (forLinking)
            return qsTr("set password and link google")
        return qsTr("set new password")
    }

    function resendLabel() {
        return resendSeconds > 0 ? qsTr("resend code in %1s").arg(resendSeconds) : qsTr("resend code")
    }

    Rectangle {
        anchors.fill: parent
        color: theme.background
    }

    Item {
        id: canvas
        width: 1180
        height: 760
        scale: Math.min(screen.width / width, screen.height / height)
        transformOrigin: Item.TopLeft
        x: Math.max(0, (screen.width - width * scale) / 2)
        y: Math.max(0, (screen.height - height * scale) / 2)

        Rectangle {
            objectName: "authPaper"
            x: 48
            y: 42
            width: 436
            height: 676
            radius: Corners.paper
            color: theme.colors.surface1 || theme.background

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 61
                width: 160
                height: 41
                source: theme.light ? "qrc:/brand/kivi-wordmark-light.svg" : "qrc:/brand/kivi-wordmark-dark.svg"
                sourceSize.width: 320
                fillMode: Image.PreserveAspectFit
                Accessible.name: qsTr("Kivi")
            }
            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 220
                width: 160
                height: 160
                source: "qrc:/brand/kivi-app-icon.png"
                sourceSize.width: 320
                fillMode: Image.PreserveAspectFit
                Accessible.ignored: true
            }
        }

        Button {
            objectName: "backButton"
            x: 542
            y: 64
            visible: screen.backShown
            enabled: !screen.busy
            flat: true
            padding: 0
            text: qsTr("← Back")
            font.pixelSize: 16
            font.family: theme.readingFont
            contentItem: Text {
                text: parent.text
                color: theme.foreground
                font: parent.font
            }
            background: Rectangle { color: "transparent" }
            onClicked: {
                screen.clearTypedSecrets()
                screen.backRequested()
            }
        }

        Flickable {
            x: 608
            y: 121
            width: 460
            height: 610
            contentWidth: width
            contentHeight: form.y + form.height + 48
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            Column {
                id: form
                x: screen.step === "signIn" ? 24 : 48
                y: screen.step === "signIn" ? 40 : 48
                width: 460 - x * 2
                spacing: 14

                Text {
                    objectName: "authHeading"
                    width: form.width
                    text: screen.heading
                    color: theme.foreground
                    font.family: theme.displayFont
                    font.pixelSize: 44
                    wrapMode: Text.Wrap
                }
                Text {
                    objectName: "authSubtitle"
                    width: form.width
                    visible: screen.subtitle !== ""
                    text: screen.subtitle
                    color: theme.colors.inkSecondary || theme.foreground
                    font.family: theme.readingFont
                    font.pixelSize: 18
                    wrapMode: Text.Wrap
                }
                Rectangle {
                    objectName: "partnerBanner"
                    visible: screen.partnerHeadline !== ""
                    width: form.width
                    implicitHeight: partnerColumn.implicitHeight + 24
                    radius: Corners.banner
                    color: theme.colors.accentWash || theme.colors.surface1
                    border.width: 1
                    border.color: theme.accent
                    Column {
                        id: partnerColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 12
                        spacing: 4
                        Text {
                            width: parent.width
                            text: screen.partnerHeadline
                            color: theme.accentText || theme.accent
                            font.pixelSize: 14
                            font.family: theme.readingFont
                            wrapMode: Text.Wrap
                        }
                        Text {
                            width: parent.width
                            text: screen.partnerSubtext
                            color: theme.colors.inkSecondary || theme.foreground
                            font.pixelSize: 12
                            font.family: theme.readingFont
                            wrapMode: Text.Wrap
                        }
                    }
                }

                Column {
                    width: form.width
                    visible: screen.step === "signIn"
                    spacing: 14
                    enabled: !screen.busy

                    Text {
                        objectName: "expiredText"
                        visible: screen.sessionExpired && !screen.creating
                        width: parent.width
                        text: qsTr("your session expired — please sign back in.")
                        color: theme.colors.inkSecondary || theme.foreground
                        font.pixelSize: 12
                        font.family: theme.readingFont
                        wrapMode: Text.Wrap
                    }
                    Button {
                        id: googleButton
                        objectName: "googleButton"
                        width: parent.width
                        height: 52
                        enabled: !screen.busy && screen.googleState !== "opening"
                        text: screen.googleState === "opening" ? qsTr("Opening Google…") : qsTr("Continue with Google")
                        Accessible.name: googleButton.text
                        topInset: 0
                        bottomInset: 0
                        leftInset: 0
                        rightInset: 0
                        onClicked: screen.googleRequested()
                        background: Rectangle {
                            radius: height / 2
                            color: theme.colors.surface2 || theme.background
                            border.width: 1
                            border.color: theme.colors.border1 || theme.foreground
                        }
                        contentItem: Item {
                            Row {
                                anchors.centerIn: parent
                                spacing: 8
                                Image {
                                    width: 19
                                    height: 19
                                    source: "qrc:/brand/google.png"
                                    sourceSize.width: 38
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    objectName: "googleLabel"
                                    text: googleButton.text
                                    color: theme.foreground
                                    font.pixelSize: 17
                                    font.family: theme.displayFont
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
                    Text {
                        objectName: "googlePending"
                        visible: screen.googleState === "stillOpen"
                        width: parent.width
                        text: qsTr("google sign-in is still open in another window — finish it there, or use your email below")
                        color: theme.colors.inkSecondary || theme.foreground
                        font.pixelSize: 12
                        font.family: theme.readingFont
                        wrapMode: Text.Wrap
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Rectangle {
                            width: (parent.width - 30) / 2
                            height: 1
                            anchors.verticalCenter: parent.verticalCenter
                            color: theme.colors.border1 || theme.foreground
                        }
                        Text {
                            text: qsTr("or")
                            color: theme.colors.inkTertiary || theme.foreground
                            font.pixelSize: 12
                            font.family: theme.readingFont
                        }
                        Rectangle {
                            width: (parent.width - 30) / 2
                            height: 1
                            anchors.verticalCenter: parent.verticalCenter
                            color: theme.colors.border1 || theme.foreground
                        }
                    }
                    AuthField {
                        id: nameField
                        objectName: "nameField"
                        visible: screen.creating
                        width: parent.width
                        placeholder: qsTr("Your name")
                        accessibleName: qsTr("Your name")
                        icon: "person"
                    }
                    AuthField {
                        id: emailField
                        objectName: "emailField"
                        width: parent.width
                        placeholder: qsTr("Email")
                        accessibleName: qsTr("Email")
                        icon: "email"
                        inputHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                        onAccepted: screen.submitted(nameField.text, text, passwordField.text)
                    }
                    PasswordField {
                        id: passwordField
                        objectName: "passwordField"
                        visible: !screen.emailCodeMode
                        width: parent.width
                        placeholder: qsTr("Password")
                        accessibleName: qsTr("Password")
                        revealName: "passwordReveal"
                        onEdited: screen.passwordEdited(value)
                        onAccepted: screen.submitted(nameField.text, emailField.text, text)
                    }
                    Item {
                        width: parent.width
                        height: signupRules.implicitHeight
                        visible: screen.creating
                        PasswordRulesView {
                            id: signupRules
                            objectName: "signupRules"
                            anchors.horizontalCenter: parent.horizontalCenter
                            length: screen.requirements.length === true
                            number: screen.requirements.number === true
                            mixed: screen.requirements.mixed === true
                            help: screen.requirements.help || ""
                        }
                    }
                    MessageLine {}
                    PrimaryButton {
                        objectName: "signInButton"
                        cornerRadius: height / 2
                        width: parent.width
                        height: 52
                        text: screen.signInLabel()
                        onClicked: screen.submitted(nameField.text, emailField.text, screen.emailCodeMode ? "" : passwordField.text)
                    }
                    Row {
                        id: linkRow
                        width: parent.width
                        Button {
                            id: createToggle
                            objectName: "createToggle"
                            flat: true
                            padding: 0
                            text: screen.creating
                                  ? qsTr("Already have an account? Sign in")
                                  : (screen.emailCodeMode ? qsTr("Use password instead") : qsTr("Create account"))
                            font.pixelSize: 13
                            font.family: theme.readingFont
                            contentItem: Text {
                                text: parent.text
                                color: theme.colors.inkSecondary || theme.foreground
                                font: parent.font
                            }
                            background: Rectangle { color: "transparent" }
                            onClicked: screen.emailCodeMode && !screen.creating ? screen.toggledEmailCode() : screen.toggledMode()
                        }
                        Item { width: Math.max(0, linkRow.width - createToggle.implicitWidth - (forgotButton.visible ? forgotButton.implicitWidth : 0)); height: 1 }
                        Button {
                            id: forgotButton
                            objectName: "forgotButton"
                            visible: !screen.creating && !screen.emailCodeMode
                            flat: true
                            padding: 0
                            text: qsTr("Forgot password")
                            font.pixelSize: 13
                            font.family: theme.readingFont
                            contentItem: Text {
                                text: parent.text
                                color: theme.colors.inkSecondary || theme.foreground
                                font: parent.font
                            }
                            background: Rectangle { color: "transparent" }
                            onClicked: screen.forgotPasswordRequested(emailField.text)
                        }
                    }
                    Button {
                        objectName: "emailCodeToggle"
                        visible: !screen.creating && !screen.emailCodeMode
                        flat: true
                        padding: 0
                        text: qsTr("Use email code")
                        font.pixelSize: 13
                        font.family: theme.readingFont
                        contentItem: Text {
                            text: parent.text
                            color: theme.colors.inkSecondary || theme.foreground
                            font: parent.font
                        }
                        background: Rectangle { color: "transparent" }
                        onClicked: screen.toggledEmailCode()
                    }
                }

                Column {
                    width: form.width
                    visible: screen.step === "emailCode"
                    spacing: 14
                    enabled: !screen.busy
                    Text {
                        width: parent.width
                        text: qsTr("we sent a code to %1").arg(screen.sentTo)
                        color: theme.colors.inkSecondary || theme.foreground
                        font.pixelSize: 18
                        font.family: theme.readingFont
                        wrapMode: Text.Wrap
                    }
                    CodeBox { id: emailCodeBox; objectName: "emailCodeBox" }
                    MessageLine {}
                    PrimaryButton {
                        objectName: "emailCodeButton"
                        cornerRadius: height / 2
                        width: parent.width
                        height: 52
                        text: screen.busy && screen.busyWith === "verifying" ? qsTr("verifying…") : qsTr("Sign in")
                        onClicked: screen.codeSubmitted(emailCodeBox.text)
                    }
                }

                Column {
                    width: form.width
                    visible: screen.step === "verification"
                    spacing: 14
                    enabled: !screen.busy
                    Text {
                        width: parent.width
                        text: qsTr("we sent a code to %1").arg(screen.sentTo)
                        color: theme.colors.inkSecondary || theme.foreground
                        font.pixelSize: 18
                        font.family: theme.readingFont
                        wrapMode: Text.Wrap
                    }
                    CodeBox { id: verificationCode; objectName: "verificationCode" }
                    MessageLine {}
                    PrimaryButton {
                        objectName: "verifyEmailButton"
                        cornerRadius: height / 2
                        width: parent.width
                        height: 52
                        text: screen.busy && screen.busyWith === "verifying" ? qsTr("verifying…") : qsTr("verify email")
                        onClicked: screen.codeSubmitted(verificationCode.text)
                    }
                    Row {
                        id: verifyLinks
                        width: parent.width
                        Button {
                            id: resendVerification
                            objectName: "resendVerification"
                            enabled: !screen.busy && screen.resendSeconds === 0
                            flat: true
                            padding: 0
                            text: screen.resendLabel()
                            font.pixelSize: 13
                            font.family: theme.readingFont
                            contentItem: Text {
                                text: parent.text
                                color: parent.enabled ? (theme.colors.inkSecondary || theme.foreground) : (theme.colors.inkTertiary || theme.foreground)
                                font: parent.font
                            }
                            background: Rectangle { color: "transparent" }
                            onClicked: screen.resendRequested()
                        }
                        Item { width: Math.max(0, verifyLinks.width - resendVerification.implicitWidth - skipButton.implicitWidth); height: 1 }
                        Button {
                            id: skipButton
                            objectName: "skipForNow"
                            flat: true
                            padding: 0
                            text: qsTr("skip for now")
                            font.pixelSize: 13
                            font.family: theme.readingFont
                            contentItem: Text {
                                text: parent.text
                                color: theme.colors.inkSecondary || theme.foreground
                                font: parent.font
                            }
                            background: Rectangle { color: "transparent" }
                            onClicked: {
                                screen.clearTypedSecrets()
                                screen.backRequested()
                            }
                        }
                    }
                }

                Column {
                    width: form.width
                    visible: screen.step === "recoveryCode"
                    spacing: 14
                    enabled: !screen.busy
                    Text {
                        width: parent.width
                        text: qsTr("we sent a recovery code to %1").arg(screen.sentTo)
                        color: theme.colors.inkSecondary || theme.foreground
                        font.pixelSize: 18
                        font.family: theme.readingFont
                        wrapMode: Text.Wrap
                    }
                    CodeBox { id: recoveryCode; objectName: "recoveryCode" }
                    MessageLine {}
                    PrimaryButton {
                        objectName: "verifyCodeButton"
                        cornerRadius: height / 2
                        width: parent.width
                        height: 52
                        text: {
                            if (screen.busy && screen.busyWith === "checking")
                                return qsTr("checking code…")
                            if (screen.busy && screen.busyWith === "sendingReset")
                                return qsTr("Sending reset email…")
                            return qsTr("verify code")
                        }
                        onClicked: screen.codeSubmitted(recoveryCode.text)
                    }
                    Button {
                        objectName: "resendRecovery"
                        visible: !screen.forLinking
                        enabled: !screen.busy && screen.resendSeconds === 0
                        flat: true
                        padding: 0
                        width: parent.width
                        text: screen.resendLabel()
                        font.pixelSize: 13
                        font.family: theme.readingFont
                        contentItem: Text {
                            text: parent.text
                            color: parent.enabled ? (theme.colors.inkSecondary || theme.foreground) : (theme.colors.inkTertiary || theme.foreground)
                            font: parent.font
                            horizontalAlignment: Text.AlignHCenter
                        }
                        background: Rectangle { color: "transparent" }
                        onClicked: screen.resendRequested()
                    }
                    LinkButton {
                        text: qsTr("back to sign in")
                        onClicked: {
                            screen.clearTypedSecrets()
                            screen.backRequested()
                        }
                    }
                }

                Column {
                    width: form.width
                    visible: screen.step === "recoveryNewPassword"
                    spacing: 14
                    enabled: !screen.busy
                    PasswordField {
                        id: newPassword
                        objectName: "newPasswordField"
                        width: parent.width
                        placeholder: qsTr("new password")
                        accessibleName: qsTr("New password")
                        onEdited: screen.passwordEdited(value)
                    }
                    PasswordField {
                        id: confirmPassword
                        objectName: "confirmPasswordField"
                        width: parent.width
                        placeholder: qsTr("confirm password")
                        accessibleName: qsTr("Confirm password")
                    }
                    Item {
                        width: parent.width
                        height: recoveryRules.implicitHeight
                        PasswordRulesView {
                            id: recoveryRules
                            objectName: "recoveryRules"
                            anchors.horizontalCenter: parent.horizontalCenter
                            length: screen.requirements.length === true
                            number: screen.requirements.number === true
                            mixed: screen.requirements.mixed === true
                            help: screen.requirements.help || ""
                        }
                    }
                    MessageLine {}
                    PrimaryButton {
                        objectName: "setPasswordButton"
                        cornerRadius: height / 2
                        width: parent.width
                        height: 52
                        text: screen.recoveryPasswordLabel()
                        onClicked: screen.newPasswordSubmitted(newPassword.text, confirmPassword.text)
                    }
                    LinkButton {
                        text: qsTr("back to sign in")
                        onClicked: {
                            screen.clearTypedSecrets()
                            screen.backRequested()
                        }
                    }
                }

                Column {
                    width: form.width
                    visible: screen.step === "linking"
                    spacing: 14
                    enabled: !screen.busy
                    Text {
                        objectName: "linkingHint"
                        width: parent.width
                        text: linkingEmailField.text.trim() === ""
                              ? qsTr("this email already has a kivi account. enter it and your password to link google — or reset the password below.")
                              : qsTr("%1 already has a kivi account. enter its password to link google — or reset it below.").arg(screen.foldAddress(linkingEmailField.text))
                        color: theme.colors.inkSecondary || theme.foreground
                        font.pixelSize: 12
                        font.family: theme.readingFont
                        wrapMode: Text.Wrap
                    }
                    AuthField {
                        id: linkingEmailField
                        objectName: "linkingEmailField"
                        width: parent.width
                        placeholder: qsTr("Email")
                        accessibleName: qsTr("Email")
                        icon: "email"
                        inputHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                        Component.onCompleted: screen.applyLinkingEmail()
                    }
                    PasswordField {
                        id: linkingPassword
                        objectName: "linkingPasswordField"
                        width: parent.width
                        placeholder: qsTr("Password")
                        accessibleName: qsTr("Password")
                    }
                    MessageLine {}
                    PrimaryButton {
                        objectName: "linkButton"
                        cornerRadius: height / 2
                        width: parent.width
                        height: 52
                        text: {
                            if (screen.busy && screen.busyWith === "sendingReset")
                                return qsTr("Sending reset email…")
                            if (screen.busy && screen.busyWith === "linking")
                                return qsTr("linking google…")
                            return qsTr("link google and sign in")
                        }
                        onClicked: screen.linkRequested(linkingEmailField.text, linkingPassword.text)
                    }
                    LinkButton {
                        objectName: "linkingForgot"
                        text: qsTr("forgot or create new password")
                        onClicked: screen.forgotLinkingPasswordRequested(linkingEmailField.text)
                    }
                }
            }
        }
    }

    onLinkingEmailChanged: applyLinkingEmail()
    onStepChanged: {
        clearTypedSecrets()
        applyLinkingEmail()
        focusCode()
    }
    onEntryChanged: {
        clearTypedSecrets()
        applyLinkingEmail()
        focusCode()
    }

    component MessageLine: Column {
        width: parent ? parent.width : 0
        visible: screen.message !== ""
        spacing: 6
        Text {
            objectName: "messageText"
            width: parent.width
            text: screen.message
            wrapMode: Text.Wrap
            font.pixelSize: 12
            font.family: theme.readingFont
            color: screen.messageKind === "status"
                   ? (theme.colors.green || theme.accent)
                   : screen.messageKind === "notice"
                     ? (theme.colors.orange || theme.foreground)
                     : (theme.colors.error || theme.foreground)
        }
        Text {
            objectName: "supportLink"
            visible: screen.supportUrl !== ""
            width: parent.width
            text: qsTr("still stuck? email us at contact@heykivi.ai")
            color: theme.colors.inkSecondary || theme.foreground
            font.pixelSize: 12
            font.family: theme.readingFont
            font.underline: true
            wrapMode: Text.Wrap
            focusPolicy: Qt.TabFocus
            activeFocusOnTab: true
            Accessible.role: Accessible.Link
            Accessible.name: text
            Keys.onReturnPressed: screen.supportRequested(screen.supportUrl)
            Keys.onEnterPressed: screen.supportRequested(screen.supportUrl)
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: screen.supportRequested(screen.supportUrl)
            }
        }
    }

    component LinkButton: Button {
        flat: true
        padding: 0
        width: parent ? parent.width : implicitWidth
        font.pixelSize: 13
        font.family: theme.readingFont
        contentItem: Text {
            text: parent.text
            color: theme.colors.inkSecondary || theme.foreground
            font: parent.font
            horizontalAlignment: Text.AlignHCenter
        }
        background: Rectangle { color: "transparent" }
    }
}
