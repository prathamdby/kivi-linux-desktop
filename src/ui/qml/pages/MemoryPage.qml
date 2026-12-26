import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: memoryPage
    objectName: "memoryPage"
    required property var shell

    function confirmForget(id) {
        shell.confirm({
            title: qsTr("Forget this memory?"),
            body: qsTr("Kivi will stop using this memory. You can restore forgotten items from Memory."),
            acceptLabel: qsTr("Forget"),
            accept: function() {
                if (id === "")
                    return;
                if (shell.dictionary.editingId === id)
                    shell.dictionary.resetForm();
                memoryModel.forget(id);
            }
        });
    }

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
                visible: !accountModel.signedIn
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
                visible: accountModel.signedIn
                Layout.fillWidth: true
                spacing: 20

                Rectangle {
                    visible: memoryModel.error !== ""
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
                            text: qsTr("Memory request failed: %1").arg(memoryModel.error)
                            textFormat: Text.PlainText
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }
                        Button {
                            text: qsTr("Reload")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: memoryModel.refresh()
                        }
                    }
                }

                Label {
                    text: qsTr("Remembered")
                    color: shell.muted
                    font.pixelSize: 13
                }
                Label {
                    visible: memoryModel.loading && memoryModel.items.length === 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Loading memory…")
                    color: shell.muted
                    font.pixelSize: 13
                }
                ColumnLayout {
                    visible: !memoryModel.loading && memoryModel.items.length === 0
                             && memoryModel.error === ""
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
                    model: memoryModel.items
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
                                    textFormat: Text.PlainText
                                    font.pixelSize: 15
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    visible: !modelData.readOnly
                                    text: qsTr("Forget")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: memoryPage.confirmForget(modelData.id || "")
                                }
                            }
                            Label {
                                visible: (modelData.description || "") !== ""
                                         && modelData.description !== modelData.canonicalWords
                                Layout.fillWidth: true
                                text: modelData.description || ""
                                textFormat: Text.PlainText
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: (modelData.scopeNames || "") !== ""
                                Layout.fillWidth: true
                                text: modelData.scopeNames || ""
                                textFormat: Text.PlainText
                                color: shell.muted
                                font.pixelSize: 11
                            }
                            Label {
                                visible: (modelData.wrongForms || []).length > 0
                                Layout.fillWidth: true
                                text: qsTr("Also heard as: %1")
                                      .arg(shell.dictionary.wrongFormList(modelData.wrongForms || []))
                                textFormat: Text.PlainText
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
                                    id: learningSwitch
                                    objectName: "memoryLearningSwitch"
                                    checked: modelData.learningEnabled === true
                                    enabled: !memoryModel.loading && !modelData.readOnly
                                    Material.roundedScale: theme.radius
                                    onToggled: memoryModel.setLearning(modelData.id || "", checked)

                                    // A change that was not saved leaves the list equal, so the row is not rebuilt.
                                    Connections {
                                        target: memoryModel
                                        function onChanged() {
                                            if (!memoryModel.loading)
                                                learningSwitch.checked = modelData.learningEnabled === true;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: memoryModel.tombstones.length > 0
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        text: qsTr("Forgotten")
                        color: shell.muted
                        font.pixelSize: 13
                    }
                    Repeater {
                        model: memoryModel.tombstones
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
                                        textFormat: Text.PlainText
                                        font.pixelSize: 14
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        visible: (modelData.reason || "") !== ""
                                        text: modelData.reason || ""
                                        textFormat: Text.PlainText
                                        color: shell.muted
                                        font.pixelSize: 11
                                    }
                                }
                                Button {
                                    text: qsTr("Restore")
                                    flat: true
                                    enabled: !memoryModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: memoryModel.restore(modelData.id || "")
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
