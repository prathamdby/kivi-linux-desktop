import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: signInPage
    required property var shell
    property bool usePassword: true
    property string lastRequestedEmail: ""

    visible: serviceLink.connected && !accountModel.signedIn
    Layout.fillWidth: true
    Layout.fillHeight: true

    function sentTo() {
        return accountModel.pendingEmail !== "" ? accountModel.pendingEmail : lastRequestedEmail;
    }

    function emailChanged() {
        return accountModel.otpSent && emailField.text.trim() !== sentTo();
    }

    function requestCode() {
        lastRequestedEmail = emailField.text.trim();
        accountModel.requestOtp(emailField.text);
    }

    Flickable {
        id: signInFlick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: Math.max(height, signInContent.implicitHeight + 48)
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: signInContent
            x: Math.max(0, (signInFlick.width - width) / 2)
            y: Math.max(24, (signInFlick.height - implicitHeight) / 2)
            width: Math.min(signInFlick.width, 460)
            spacing: 14

            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 80
                Layout.preferredHeight: 41
                source: theme.light ? "qrc:/brand/kivi-wordmark-light.svg" : "qrc:/brand/kivi-wordmark-dark.svg"
                sourceSize.width: 160
                sourceSize.height: 82
                fillMode: Image.PreserveAspectFit
            }
            Label {
                objectName: "signInTitle"
                Layout.fillWidth: true
                text: qsTr("Sign in to Kivi")
                font.pixelSize: 36
                font.family: theme.displayFont
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Use your Sarvam account to dictate. Audio goes to Sarvam's dictation service.")
                wrapMode: Text.Wrap
                color: shell.muted
            }
            Button {
                id: googleButton
                objectName: "googleSignInButton"
                Layout.fillWidth: true
                implicitHeight: 46
                text: accountModel.oauthPending ? qsTr("Opening Google…") : qsTr("Continue with Google")
                enabled: !accountModel.busy
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Material.FullScale
                opacity: googleButton.enabled ? 1.0 : 0.6
                onClicked: accountModel.signInWithGoogle()
                background: Rectangle {
                    color: googleButton.hovered
                           ? (theme.colors.sideRowHover || theme.colors.surface2)
                           : (theme.colors.surface2 || theme.background)
                    border.color: theme.colors.border2 || shell.muted
                    radius: height / 2
                }
                contentItem: Item {
                    RowLayout {
                        anchors.centerIn: parent
                        spacing: 9
                        Image {
                            source: "qrc:/brand/google.png"
                            sourceSize.width: 38
                            sourceSize.height: 39
                            Layout.preferredWidth: 19
                            Layout.preferredHeight: 19
                            fillMode: Image.PreserveAspectFit
                        }
                        Label {
                            text: googleButton.text
                            font: googleButton.font
                            color: theme.foreground
                        }
                    }
                }
            }
            Label {
                visible: accountModel.oauthPending
                Layout.fillWidth: true
                text: qsTr("Finish signing in in your browser. Waiting for Google…")
                color: shell.muted
                wrapMode: Text.Wrap
            }
            Button {
                visible: accountModel.oauthPending
                Layout.alignment: Qt.AlignLeft
                flat: true
                text: qsTr("Cancel sign-in")
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Corners.control
                onClicked: accountModel.cancelGoogleSignIn()
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 2
                spacing: 10
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: theme.colors.hairline || theme.colors.border1
                }
                Label {
                    text: qsTr("or")
                    color: theme.colors.inkTertiary || shell.muted
                    font.pixelSize: 12
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: theme.colors.hairline || theme.colors.border1
                }
            }
            TextField {
                id: emailField
                objectName: "emailField"
                Layout.fillWidth: true
                placeholderText: qsTr("Email")
                Accessible.name: qsTr("Email")
                inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                enabled: !accountModel.busy
                Material.roundedScale: Material.FullScale
                background: Rectangle {
                    implicitWidth: 120
                    implicitHeight: parent.Material.textFieldHeight
                    color: theme.background
                    border.width: 1
                    border.color: parent.activeFocus
                                   ? theme.accent
                                   : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                    radius: height / 2
                }
                onAccepted: {
                    if (signInPage.usePassword)
                        accountModel.signInWithPassword(emailField.text, passwordField.text);
                    else if (!accountModel.otpSent || signInPage.emailChanged())
                        signInPage.requestCode();
                    else
                        codeField.forceActiveFocus();
                }
            }
            RowLayout {
                visible: accountModel.otpSent && !signInPage.usePassword
                Layout.fillWidth: true
                spacing: 8

                TextField {
                    id: codeField
                    objectName: "codeField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("6-digit code")
                    enabled: !accountModel.busy
                    Material.roundedScale: Material.FullScale
                    background: Rectangle {
                        implicitWidth: 120
                        implicitHeight: parent.Material.textFieldHeight
                        color: theme.background
                        border.width: 1
                        border.color: parent.activeFocus
                                       ? theme.accent
                                       : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                        radius: height / 2
                    }
                    onAccepted: accountModel.submitOtp(text)
                }
                PrimaryButton {
                    id: verifyButton
                    objectName: "verifyButton"
                    text: qsTr("Sign in")
                    enabled: !accountModel.busy && codeField.text.length > 0
                    onClicked: accountModel.submitOtp(codeField.text)
                }
            }
            TextField {
                id: passwordField
                objectName: "passwordField"
                visible: signInPage.usePassword
                Layout.fillWidth: true
                placeholderText: qsTr("Password")
                Accessible.name: qsTr("Password")
                echoMode: TextInput.Password
                enabled: !accountModel.busy
                Material.roundedScale: Material.FullScale
                background: Rectangle {
                    implicitWidth: 120
                    implicitHeight: parent.Material.textFieldHeight
                    color: theme.background
                    border.width: 1
                    border.color: parent.activeFocus
                                   ? theme.accent
                                   : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                    radius: height / 2
                }
                onAccepted: accountModel.signInWithPassword(emailField.text, text)
            }
            PrimaryButton {
                id: signInButton
                objectName: "signInButton"
                Layout.fillWidth: true
                visible: signInPage.usePassword || !accountModel.otpSent || signInPage.emailChanged()
                text: signInPage.usePassword ? qsTr("Sign in") : qsTr("Send code")
                enabled: !accountModel.busy && emailField.text.length > 0
                         && (!signInPage.usePassword || passwordField.text.length > 0)
                onClicked: {
                    if (signInPage.usePassword)
                        accountModel.signInWithPassword(emailField.text, passwordField.text);
                    else
                        signInPage.requestCode();
                }
            }
            Button {
                Layout.alignment: Qt.AlignLeft
                flat: true
                text: signInPage.usePassword ? qsTr("Use email code") : qsTr("Use password instead")
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Corners.control
                onClicked: signInPage.usePassword = !signInPage.usePassword
            }
            Label {
                visible: accountModel.busy && !accountModel.oauthPending
                text: qsTr("Working…")
                color: shell.muted
            }
            Rectangle {
                visible: serviceLink.error !== ""
                Layout.fillWidth: true
                implicitHeight: signInError.implicitHeight + 20
                color: "transparent"
                border.color: shell.danger
                radius: Corners.row

                RowLayout {
                    id: signInError
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: serviceLink.error
                        color: shell.danger
                        wrapMode: Text.Wrap
                    }
                    Button {
                        text: qsTr("Dismiss")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: Corners.control
                        onClicked: serviceLink.clearError()
                    }
                }
            }
        }
    }
}
