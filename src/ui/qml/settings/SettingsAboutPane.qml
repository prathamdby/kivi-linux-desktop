import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPane {
    id: pane
    title: "About"

    // "dev", "managed" (no check), "idle", "checking", "available", "uptodate" or "failed"
    property string updateState: "managed"
    property string endpointKind: "prod"
    property string endpointHost: ""
    property string endpointOverrideSource: ""
    property string authRealmOverrideSource: ""
    property string testSerialOverrideSource: ""
    readonly property bool diagnosticsActive: endpointKind !== "prod" || endpointOverrideSource !== ""
                                              || authRealmOverrideSource !== "" || testSerialOverrideSource !== ""
    readonly property string contactAddress: "contact@heykivi.ai"
    readonly property alias helpPopup: help

    signal checkUpdatesRequested()
    signal openUrlRequested(string url)
    // Answer with showDelivery().
    signal emailLogsRequested()
    // Answer with showCopyResult().
    signal copyContactRequested(string address)

    // "draft", "draftWithAttachment", "attachManually", "copied", "cancelled" or "failed"
    function showDelivery(delivery) {
        help.busy = false;
        if (delivery === "draft" || delivery === "draftWithAttachment") {
            help.close();
        } else if (delivery === "attachManually") {
            help.say("Your mail app couldn't attach the logs, so we opened a draft and showed the log file in your file manager. Drag it into the email.", false);
        } else if (delivery === "copied") {
            help.say("No mail app found — we copied " + contactAddress + " and the message. Paste them into an email.", false);
        } else if (delivery !== "cancelled") {
            help.say("We couldn't open a mail draft. Copy the contact email and write to us.", true);
        }
    }

    function showCopyResult(copied) {
        help.say(copied ? "Copied " + contactAddress : "Couldn't copy. Try again.", !copied);
    }

    component SocialButton: SettingsButton {
        id: social
        property string url
        property string mark
        leftPadding: 0
        rightPadding: 0
        implicitWidth: 34
        ToolTip.visible: hovered
        ToolTip.text: url.replace("https://", "").replace("www.", "")
        onClicked: pane.openUrlRequested(url)
        contentItem: Item {
            Canvas {
                anchors.centerIn: parent
                width: 15
                height: 15
                property color ink: theme.foreground
                onInkChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d");
                    ctx.reset();
                    ctx.scale(width / 24, height / 24);
                    ctx.fillStyle = ink;
                    ctx.strokeStyle = ink;
                    if (social.mark === "x") {
                        ctx.path = "M18.9,2 L22,2 15.23,9.74 23.2,22 16.96,22 12.07,15.6 6.5,22 3.34,22 10.58,13.72 2.4,2 8.8,2 13.22,7.85 Z M17.8,20.1 L19.52,20.1 7.86,3.8 6.02,3.8 Z";
                        ctx.fillRule = Qt.OddEvenFill;
                        ctx.fill();
                        return;
                    }
                    ctx.lineWidth = 2;
                    ctx.beginPath();
                    ctx.roundedRect(3, 3, 18, 18, 5.3, 5.3);
                    ctx.stroke();
                    ctx.beginPath();
                    ctx.arc(12, 12, 4.1, 0, 2 * Math.PI);
                    ctx.stroke();
                    ctx.beginPath();
                    ctx.arc(17.15, 6.85, 1.2, 0, 2 * Math.PI);
                    ctx.fill();
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.rightMargin: 10
        Layout.topMargin: 4
        Layout.bottomMargin: 12
        spacing: 14

        Image {
            Layout.preferredWidth: 56
            Layout.preferredHeight: 56
            source: "qrc:/brand/kivi-app-icon.png"
            sourceSize.width: 112
            sourceSize.height: 112
        }
        Label {
            Layout.fillWidth: true
            text: "kivi"
            color: theme.colors.accentText
            font.family: theme.displayFont
            font.pixelSize: 30
        }
        SettingsButton {
            id: helpButton
            objectName: "Settings.Control.help"
            Accessible.name: "Help"
            ToolTip.visible: hovered && !help.visible
            ToolTip.text: "Something not working? Send us your logs"
            text: "Help"
            onClicked: {
                help.result = "";
                help.open();
            }
            contentItem: Row {
                spacing: 7

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    radius: 8
                    color: "transparent"
                    border.width: 1.5
                    border.color: theme.foreground

                    Text {
                        anchors.centerIn: parent
                        text: "?"
                        color: theme.foreground
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: helpButton.text
                    font: helpButton.font
                    color: theme.foreground
                }
            }

            Popup {
                id: help
                objectName: "helpPopup"
                property bool busy: false
                property string result: ""
                property bool failed: false

                function say(text, isFailure) {
                    result = text;
                    failed = isFailure;
                }

                x: helpButton.width - width
                y: helpButton.height + 8
                width: 380
                padding: 20
                focus: true
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                enter: null
                exit: null

                background: Rectangle {
                    radius: Math.min(14, theme.radius)
                    color: theme.colors.surface2
                    border.color: theme.colors.border1
                }

                contentItem: ColumnLayout {
                    spacing: 8

                    Label {
                        objectName: "helpTitle"
                        Layout.fillWidth: true
                        text: "Something not working?"
                        color: theme.foreground
                        font.pixelSize: 19
                        font.weight: Font.Bold
                        wrapMode: Text.Wrap
                    }
                    Label {
                        objectName: "helpBody"
                        Layout.fillWidth: true
                        text: "Send us Kivi's recent logs and we'll take a look. Your mail app opens a draft to " + pane.contactAddress + " with them attached — add a line about what happened, then hit send."
                        color: theme.colors.inkSecondary
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                    Label {
                        objectName: "helpPrivacy"
                        Layout.fillWidth: true
                        text: "Logs are app events and errors since Kivi last started — what you said stays out of them. Don't quit Kivi first."
                        color: theme.colors.inkTertiary
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        Layout.topMargin: 8
                        spacing: 8

                        SettingsButton {
                            objectName: "EmailLogs"
                            primary: true
                            enabled: !help.busy
                            text: help.busy ? "Preparing…" : "Email us with logs"
                            onClicked: {
                                help.busy = true;
                                pane.emailLogsRequested();
                            }
                            Keys.onReturnPressed: clicked()
                        }
                        SettingsButton {
                            objectName: "CopyContactEmail"
                            text: "Copy contact email"
                            onClicked: pane.copyContactRequested(pane.contactAddress)
                        }
                    }
                    Label {
                        objectName: "helpResult"
                        visible: help.result !== ""
                        Layout.fillWidth: true
                        text: help.result
                        color: help.failed ? theme.colors.danger : theme.colors.inkSecondary
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
                    }
                }
            }
        }
    }

    SettingsSection {
        SettingsRow {
            objectName: "Settings.Control.software_updates"
            label: "Software updates"
            caption: pane.updateState === "managed" || pane.updateState === "dev"
                     ? "" : "Checks automatically for the latest version of Kivi."

            ColumnLayout {
                spacing: 4

                Label {
                    objectName: "updateStatus"
                    visible: text !== ""
                    Layout.alignment: Qt.AlignRight
                    Layout.preferredWidth: Math.min(260, implicitWidth)
                    Layout.maximumWidth: 260
                    text: ({
                        managed: "Updates come from your package manager.",
                        available: "Update available — update through your package manager",
                        uptodate: "Kivi is up to date.",
                        failed: "Check your internet connection."
                    })[pane.updateState] || ""
                    color: theme.colors.inkSecondary
                    font.pixelSize: 13
                    horizontalAlignment: Text.AlignRight
                    wrapMode: Text.Wrap
                }
                SettingsButton {
                    objectName: "updateButton"
                    visible: pane.updateState !== "managed"
                    Layout.alignment: Qt.AlignRight
                    enabled: pane.updateState !== "dev" && pane.updateState !== "checking"
                    text: pane.updateState === "dev" ? "Unavailable (dev build)"
                          : pane.updateState === "checking" ? "Checking…"
                          : pane.updateState === "failed" ? "Try again" : "Check now"
                    onClicked: pane.checkUpdatesRequested()
                }
            }
        }
    }

    SettingsSection {
        title: "Follow Kivi"

        SettingsRow {
            objectName: "Settings.Control.come_talk_to_us"
            label: "Come talk to us"
            caption: "@heykiviai"

            SocialButton {
                objectName: "followX"
                Accessible.name: "X"
                url: "https://x.com/heykiviai"
                mark: "x"
            }
            SocialButton {
                objectName: "followInstagram"
                Layout.leftMargin: 2
                Accessible.name: "Instagram"
                url: "https://www.instagram.com/heykiviai"
                mark: "instagram"
            }
        }
    }

    SettingsSection {
        SettingsRow {
            objectName: "Settings.Control.privacy_policy"
            label: "Privacy policy"

            SettingsButton {
                objectName: "privacyPolicyButton"
                text: "Open ↗"
                ToolTip.visible: hovered
                ToolTip.text: "https://heykivi.ai/privacy"
                onClicked: pane.openUrlRequested("https://heykivi.ai/privacy")
            }
        }
    }

    SettingsSection {
        objectName: "diagnosticsSection"
        title: "Diagnostics"
        visible: pane.diagnosticsActive

        SettingsRow {
            label: "Service"
            caption: "Which Kivi-service this build talks to. Normally the endpoint baked in at build time."

            Label {
                objectName: "diagnosticsService"
                Layout.maximumWidth: 260
                Layout.preferredWidth: Math.min(260, implicitWidth)
                text: pane.endpointOverrideSource === "" ? pane.endpointKind
                      : pane.endpointKind + " - OVERRIDDEN to " + pane.endpointHost + " (via " + pane.endpointOverrideSource + ")"
                color: pane.endpointOverrideSource === "" ? theme.colors.inkTertiary : theme.colors.accentText
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }
        SettingsRow {
            visible: pane.authRealmOverrideSource !== ""
            label: "Auth realm"
            caption: "Sign-in is going to the staging realm. Testing only."

            Label {
                objectName: "diagnosticsRealm"
                Layout.maximumWidth: 260
                Layout.preferredWidth: Math.min(260, implicitWidth)
                text: "STAGING - not prod (via " + pane.authRealmOverrideSource + ")"
                color: theme.colors.accentText
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }
        SettingsRow {
            visible: pane.testSerialOverrideSource !== ""
            label: "Test serial"
            caption: "A campaign serial is being used instead of this machine's. Testing only."

            Label {
                objectName: "diagnosticsSerial"
                Layout.maximumWidth: 260
                Layout.preferredWidth: Math.min(260, implicitWidth)
                text: "Standing in for this device (via " + pane.testSerialOverrideSource + ")"
                color: theme.colors.accentText
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }
    }
}
