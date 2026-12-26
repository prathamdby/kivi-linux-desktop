import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: recordPage
    required property var shell

    readonly property bool dictating: recordModel.phase === "connecting" || recordModel.phase === "listening"
                                      || recordModel.phase === "finishing"

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.leftMargin: 32
        anchors.rightMargin: 32
        anchors.topMargin: shell.height < 640 ? 16 : 32
        anchors.bottomMargin: shell.height < 640 ? 16 : 32
        spacing: 24

        Label {
            objectName: "serviceStatus"
            visible: !serviceLink.showing && !serviceLink.outdated
            Layout.fillWidth: true
            text: serviceLink.serviceFailed
                  ? qsTr("The Kivi service could not be started. Trying again…")
                  : qsTr("Starting the Kivi service…")
            color: serviceLink.serviceFailed ? shell.danger : shell.muted
            wrapMode: Text.Wrap
            font.pixelSize: 15
        }

        SignInPage {
            id: signInPage
            shell: recordPage.shell
        }

        Item {
            visible: serviceLink.showing && accountModel.signedIn
            Layout.fillWidth: true
            Layout.fillHeight: true

            Flickable {
                id: recordFlick
                anchors.fill: parent
                clip: true
                contentWidth: width
                contentHeight: Math.max(height, recordColumn.implicitHeight + 64)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                ColumnLayout {
                    id: recordColumn
                    readonly property int sideMargin: 32
                    x: Math.max(sideMargin, (recordFlick.width - width) / 2)
                    y: sideMargin
                    width: Math.min(1040, Math.max(0, recordFlick.width - 2 * sideMargin))
                    height: Math.max(implicitHeight, recordFlick.height - 2 * sideMargin)
                    spacing: 24

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            text: qsTr("Record")
                            font.pixelSize: 32
                            font.family: theme.displayFont
                        }
                    }

                    Rectangle {
                        id: recordLimitCallout
                        objectName: "recordLimitCallout"
                        visible: accountModel.signedIn && usageModel.planUsage.limitReached === true
                                 && (usageModel.planUsage.limitText || "") !== ""
                        Layout.fillWidth: true
                        implicitHeight: recordLimitText.implicitHeight + 24
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.danger || theme.colors.error || theme.accent
                        radius: Math.min(10, theme.radius)

                        Label {
                            id: recordLimitText
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: 12
                            text: usageModel.planUsage.limitText || ""
                            textFormat: Text.PlainText
                            color: theme.colors.danger || theme.colors.error || theme.accent
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                    }

                    Rectangle {
                        id: recordStage
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 320
                        implicitHeight: recordStageContent.implicitHeight + 64
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        radius: Math.min(16, theme.radius)

                        GridLayout {
                            id: recordStageContent
                            anchors.fill: parent
                            anchors.margins: 32
                            columns: width >= 720 ? 2 : 1
                            columnSpacing: 32
                            rowSpacing: 24

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.preferredWidth: 420
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 16

                                Label {
                                    objectName: "phaseLabel"
                                    Layout.fillWidth: true
                                    text: recordModel.phase === "connecting" ? qsTr("Connecting to Kivi…")
                                          : recordModel.phase === "listening" ? qsTr("Listening…")
                                          : recordModel.phase === "finishing" ? qsTr("Moving your words…")
                                          : qsTr("Ready to dictate")
                                    font.pixelSize: recordStage.width < 560 ? 34 : 40
                                    font.family: theme.displayFont
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    visible: recordModel.phase === "idle"
                                    Layout.fillWidth: true
                                    text: qsTr("Say what you mean. Kivi types it into the app in front of you.")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 14
                                }
                                RowLayout {
                                    spacing: 12

                                    PrimaryButton {
                                        id: dictationButton
                                        objectName: "dictationButton"
                                        text: recordPage.dictating ? qsTr("Stop") : qsTr("Start dictation")
                                        implicitHeight: 44
                                        enabled: recordModel.phase !== "finishing"
                                        onClicked: shell.primaryAction()
                                    }
                                    Button {
                                        visible: recordPage.dictating
                                        implicitHeight: 44
                                        flat: true
                                        text: qsTr("Cancel")
                                        enabled: recordModel.phase !== "finishing"
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: recordModel.cancelDictation()
                                    }
                                }
                                Flow {
                                    Layout.fillWidth: true
                                    visible: recordModel.phase === "idle"
                                    spacing: 8

                                    RowLayout {
                                        spacing: 6
                                        Keycap { label: "Alt" }
                                        Keycap { label: "Space" }
                                        Label {
                                            text: qsTr("Toggle dictation in any app")
                                            color: shell.muted
                                            font.pixelSize: 12
                                        }
                                    }
                                    RowLayout {
                                        spacing: 6
                                        Keycap { label: "Right Alt" }
                                        Label {
                                            text: qsTr("Hold to talk in any app")
                                            color: shell.muted
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.minimumWidth: 280
                                Layout.preferredWidth: 380
                                Layout.minimumHeight: 180
                                Layout.preferredHeight: 220
                                color: theme.colors.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                Label {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.margins: 16
                                    text: qsTr("Microphone")
                                    color: shell.muted
                                    font.pixelSize: 11
                                }

                                RecordWave {
                                    anchors.fill: parent
                                    anchors.margins: 24
                                    active: recordModel.phase === "connecting" || recordModel.phase === "listening"
                                    frozen: recordModel.phase === "finishing"
                                    level: recordModel.micLevel
                                }
                            }
                        }
                    }

                    Rectangle {
                        visible: serviceLink.error !== ""
                        Layout.fillWidth: true
                        implicitHeight: recordError.implicitHeight + 24
                        color: "transparent"
                        border.color: shell.danger
                        radius: Math.min(8, theme.radius)

                        RowLayout {
                            id: recordError
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 12
                            spacing: 10

                            Label {
                                Layout.fillWidth: true
                                text: serviceLink.error
                                textFormat: Text.PlainText
                                color: shell.danger
                                wrapMode: Text.Wrap
                            }
                            Button {
                                text: qsTr("Dismiss")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: serviceLink.clearError()
                            }
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        visible: recordModel.partialText !== "" || recordModel.lastText !== "" || recordModel.outputWarning !== ""
                        columns: recordModel.partialText !== "" && recordModel.lastText !== "" && width >= 720 ? 2 : 1
                        columnSpacing: 24
                        rowSpacing: 24

                        Rectangle {
                            visible: recordModel.partialText !== ""
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            implicitHeight: partialTextColumn.implicitHeight + 40
                            color: theme.colors.surface1 || theme.background
                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                            radius: Math.min(12, theme.radius)

                            ColumnLayout {
                                id: partialTextColumn
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 20
                                spacing: 8

                                Label {
                                    text: qsTr("Live transcript")
                                    color: shell.muted
                                    font.pixelSize: 12
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: recordModel.partialText
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 15
                                }
                            }
                        }
                        Rectangle {
                            visible: recordModel.lastText !== "" || recordModel.outputWarning !== ""
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            implicitHeight: lastDictationColumn.implicitHeight + 40
                            color: theme.colors.surface1 || theme.background
                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                            radius: Math.min(12, theme.radius)

                            ColumnLayout {
                                id: lastDictationColumn
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 20
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        text: qsTr("Last dictation")
                                        color: shell.muted
                                        font.pixelSize: 12
                                    }
                                    Item { Layout.fillWidth: true }
                                    Button {
                                        text: qsTr("Retry")
                                        flat: true
                                        visible: recordModel.lastTakeRetryable && recordModel.lastTakeId !== ""
                                        enabled: accountModel.signedIn && !recordModel.retrying
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: historyModel.retry(recordModel.lastTakeId)
                                    }
                                    Button {
                                        text: qsTr("Copy")
                                        flat: true
                                        enabled: recordModel.lastText !== ""
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: clipboardModel.copyText(recordModel.lastText)
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: recordModel.lastText
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 16
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: recordModel.outputWarning !== ""
                                    text: recordModel.outputWarning
                                    textFormat: Text.PlainText
                                    color: shell.danger
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 13
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
