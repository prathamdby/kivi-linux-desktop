import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: memoryPage
    objectName: "memoryPage"
    required property var shell

    Flickable {
        id: memoryFlick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: memoryColumn.implicitHeight + 64
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: memoryColumn
            readonly property int sideMargin: 32
            x: Math.max(sideMargin, (memoryFlick.width - width) / 2)
            y: sideMargin
            width: Math.min(960, Math.max(0, memoryFlick.width - 2 * sideMargin))
            spacing: 20

            Label {
                text: qsTr("Memory")
                font.pixelSize: 32
                font.family: theme.displayFont
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("What Kivi remembers from your corrections and dictionary.")
                color: shell.muted
                wrapMode: Text.Wrap
            }

            Rectangle {
                visible: !backend.signedIn
                Layout.fillWidth: true
                implicitHeight: signedOutMemory.implicitHeight + 48
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Math.min(12, theme.radius)

                ColumnLayout {
                    id: signedOutMemory
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 24
                    spacing: 8
                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        source: "qrc:/brand/kivi-bird.png"
                        sourceSize.width: 64
                        sourceSize.height: 60
                        fillMode: Image.PreserveAspectFit
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Sign in to manage memory.")
                        font.pixelSize: 16
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Memory syncs with your Sarvam account.")
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                }
            }

            ColumnLayout {
                visible: backend.signedIn
                Layout.fillWidth: true
                spacing: 20

                Rectangle {
                    visible: backend.memoryError !== ""
                    Layout.fillWidth: true
                    implicitHeight: memoryErrorRow.implicitHeight + 20
                    color: "transparent"
                    border.color: shell.danger
                    radius: Math.min(8, theme.radius)
                    RowLayout {
                        id: memoryErrorRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 10
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Memory request failed: %1").arg(backend.memoryError)
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }
                        Button {
                            text: qsTr("Reload")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: backend.refreshMemory()
                        }
                    }
                }

                Label {
                    text: qsTr("Remembered")
                    color: shell.muted
                    font.pixelSize: 13
                }
                Label {
                    visible: backend.memoryLoading && backend.memoryItems.length === 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Loading memory…")
                    color: shell.muted
                    font.pixelSize: 13
                }
                ColumnLayout {
                    visible: !backend.memoryLoading && backend.memoryItems.length === 0
                             && backend.memoryError === ""
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Nothing remembered yet")
                        font.pixelSize: 15
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Teach Kivi a word in Dictionary, or let it learn from your corrections.")
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                }
                Repeater {
                    model: backend.memoryItems
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: memoryCardColumn.implicitHeight + 32
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        radius: Math.min(12, theme.radius)

                        ColumnLayout {
                            id: memoryCardColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.canonicalWords || ""
                                    font.pixelSize: 15
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    visible: !modelData.readOnly
                                    text: qsTr("Forget")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: {
                                        shell.pendingMemoryId = modelData.id || "";
                                        shell.confirmation.clearAll = false;
                                        shell.confirmation.shortcutDelete = false;
                                        shell.confirmation.dictionaryDelete = false;
                                        shell.confirmation.memoryForget = true;
                                        shell.confirmation.open();
                                    }
                                }
                            }
                            Label {
                                visible: (modelData.description || "") !== ""
                                         && modelData.description !== modelData.canonicalWords
                                Layout.fillWidth: true
                                text: modelData.description || ""
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: (modelData.scopeNames || "") !== ""
                                Layout.fillWidth: true
                                text: modelData.scopeNames || ""
                                color: shell.muted
                                font.pixelSize: 11
                            }
                            Label {
                                visible: (modelData.wrongForms || []).length > 0
                                Layout.fillWidth: true
                                text: qsTr("Also heard as: %1")
                                      .arg(shell.dictionary.wrongFormList(modelData.wrongForms || []))
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Learn from corrections")
                                    color: shell.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                                Switch {
                                    checked: modelData.learningEnabled === true
                                    enabled: !backend.memoryLoading && !modelData.readOnly
                                    Material.roundedScale: theme.radius
                                    onToggled: backend.setMemoryLearning(modelData.id || "", checked)
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: backend.memoryTombstones.length > 0
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        text: qsTr("Forgotten")
                        color: shell.muted
                        font.pixelSize: 13
                    }
                    Repeater {
                        model: backend.memoryTombstones
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: tombstoneRow.implicitHeight + 24
                            color: theme.colors.surface1 || theme.background
                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                            radius: Math.min(12, theme.radius)
                            RowLayout {
                                id: tombstoneRow
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.margins: 12
                                spacing: 8
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        text: modelData.canonicalWords || ""
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        visible: (modelData.reason || "") !== ""
                                        text: modelData.reason || ""
                                        color: shell.muted
                                        font.pixelSize: 11
                                    }
                                }
                                Button {
                                    text: qsTr("Restore")
                                    flat: true
                                    enabled: !backend.memoryLoading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.restoreMemoryTombstone(modelData.id || "")
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
