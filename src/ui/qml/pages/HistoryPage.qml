import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: historyPage
    required property var shell
    readonly property alias searchText: historySearchField.text

    function confirmDelete(id) {
        shell.confirm({
            title: qsTr("Delete this dictation?"),
            body: qsTr("This removes the dictation from this computer."),
            acceptLabel: qsTr("Delete dictation"),
            accept: function() {
                if (id !== "")
                    historyModel.deleteTake(id);
            }
        });
    }

    function formatWhen(iso) {
        // Reading the language re-evaluates the date format on a language switch.
        const date = new Date(iso);
        if (isNaN(date.getTime()))
            return iso + "";
        const formatted = Qt.locale().toString(date, "MMM d, HH:mm");
        return translator.language ? formatted : formatted;
    }

    ColumnLayout {
        x: Math.max(32, (parent.width - width) / 2)
        y: 32
        width: Math.min(960, Math.max(0, parent.width - 64))
        height: Math.max(0, parent.height - 64)
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: qsTr("History")
                font.pixelSize: 32
                font.family: theme.displayFont
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Refresh")
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Material.FullScale
                onClicked: historyModel.refresh()
            }
            Button {
                text: qsTr("Retry all")
                flat: true
                visible: accountModel.signedIn && historyModel.items.some(function(item) {
                    return item.canRetry === true;
                })
                enabled: !recordModel.retrying
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Material.FullScale
                onClicked: historyModel.retryAll()
            }
            Label {
                visible: recordModel.retrying
                text: qsTr("Retrying…")
                color: shell.muted
                font.pixelSize: 12
            }
            Button {
                text: qsTr("Clear history")
                flat: true
                enabled: historyModel.items.length > 0
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Corners.control
                onClicked: shell.confirm({
                    title: qsTr("Clear all history?"),
                    body: qsTr("This removes every saved dictation from this computer."),
                    acceptLabel: qsTr("Clear history"),
                    accept: function() { historyModel.clear(); }
                })
            }
        }

        TextField {
            id: historySearchField
            objectName: "historySearchField"
            Layout.fillWidth: true
            Layout.maximumWidth: 420
            placeholderText: qsTr("Search history")
            Accessible.name: qsTr("Search history")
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
            onTextEdited: historyModel.search(text)
            onAccepted: historyModel.search(text)
        }

        Item {
            visible: historyModel.items.length === 0
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 10
                Image {
                    Layout.alignment: Qt.AlignHCenter
                    source: "qrc:/brand/kivi-bird.png"
                    sourceSize.width: 76
                    sourceSize.height: 72
                    fillMode: Image.PreserveAspectFit
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: historySearchField.text.length > 0
                          ? qsTr("No matching dictations")
                          : qsTr("No dictations yet")
                    color: shell.muted
                    font.pixelSize: 15
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 360
                    horizontalAlignment: Text.AlignHCenter
                    text: historySearchField.text.length > 0
                          ? qsTr("No dictations match that search. Try another term or clear the search.")
                          : qsTr("Finished dictations appear here. Press Space to record your first one.")
                    color: shell.muted
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }
            }
        }

        ListView {
            id: historyList
            objectName: "historyList"
            visible: historyModel.items.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 8
            model: historyModel.items

            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                height: historyContent.implicitHeight + 32
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.selection
                radius: Corners.row

                ColumnLayout {
                    id: historyContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    anchors.topMargin: 12
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        text: modelData.status === "failed"
                              ? qsTr("Failed: %1").arg(modelData.error)
                              : (modelData.status === "rawOnly" || modelData.status === "suspect"
                                 || modelData.status === "audioPending")
                                ? (modelData.raw_text !== "" ? modelData.raw_text : qsTr("Couldn't safely finish this take"))
                                : modelData.formatted_text
                        color: (modelData.status === "failed" || modelData.status === "rawOnly"
                                || modelData.status === "suspect" || modelData.status === "audioPending")
                               ? shell.danger : theme.foreground
                        wrapMode: Text.Wrap
                        maximumLineCount: 4
                        elide: Text.ElideRight
                        font.pixelSize: 15
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: modelData.app_name !== "" ? modelData.app_name : qsTr("Unknown app")
                            color: shell.muted
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                        Label {
                            text: historyPage.formatWhen(modelData.created_at)
                            color: shell.muted
                            font.pixelSize: 11
                        }
                        Button {
                            text: qsTr("Retry")
                            flat: true
                            visible: accountModel.signedIn && modelData.canRetry === true
                            enabled: !recordModel.retrying
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Material.FullScale
                            onClicked: historyModel.retry(modelData.id)
                        }
                        Button {
                            text: qsTr("Copy")
                            flat: true
                            enabled: modelData.formatted_text !== "" || modelData.raw_text !== ""
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Material.FullScale
                            onClicked: clipboardModel.copyText(modelData.formatted_text !== "" ? modelData.formatted_text : modelData.raw_text)
                        }
                        Button {
                            text: qsTr("Delete")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Corners.control
                            onClicked: historyPage.confirmDelete(modelData.id || "")
                        }
                    }
                }
            }
        }
    }
}
