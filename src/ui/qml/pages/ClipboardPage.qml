import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: clipboardPage
    objectName: "clipboardPage"
    required property var shell

    function clipboardPreview(text) {
        const trimmed = (text || "").trim();
        if (trimmed.length <= 500)
            return trimmed;
        let cut = 500;
        const code = trimmed.charCodeAt(cut - 1);
        if (code >= 0xD800 && code <= 0xDBFF)
            cut -= 1;
        return trimmed.slice(0, cut) + "…";
    }

    function clipboardAge(iso) {
        const date = new Date(iso);
        if (isNaN(date.getTime()))
            return "";
        const minutes = Math.floor((Date.now() - date.getTime()) / 60000);
        if (minutes < 1)
            return qsTr("now");
        if (minutes < 60)
            return qsTr("%1m").arg(minutes);
        const hours = Math.floor(minutes / 60);
        if (hours < 24)
            return qsTr("%1h").arg(hours);
        return qsTr("%1d").arg(Math.floor(hours / 24));
    }

    function clipboardRowsFor(filter, query) {
        const source = clipboardModel.rows || [];
        const needle = (query || "").trim().toLowerCase();
        const result = [];
        for (let i = 0; i < source.length; ++i) {
            const row = source[i];
            if (!row)
                continue;
            const kind = row.source || "general";
            if (filter !== "all" && kind !== filter && kind !== "clubbed")
                continue;
            if (needle !== "" && (row.text || "").toLowerCase().indexOf(needle) < 0)
                continue;
            result.push(row);
        }
        return result;
    }

    property string filter: "all"
    property string query: ""
    property string copiedId: ""
    readonly property bool historyEnabled: accountModel.signedIn && settingsModel.clipboardHistory
    readonly property var filteredRows: clipboardPage.clipboardRowsFor(clipboardPage.filter, clipboardPage.query)

    function copyRow(row) {
        if (!row || !row.text)
            return;
        clipboardModel.copyClip(row.text);
        clipboardPage.copiedId = row.id || "";
        copiedTimer.restart();
    }

    function requestForget(row) {
        const text = row && row.text ? row.text : "";
        shell.confirm({
            title: qsTr("Forget this clip?"),
            body: qsTr("This removes the clip from this computer."),
            acceptLabel: qsTr("Forget clip"),
            accept: function() {
                if (text !== "")
                    clipboardModel.remove(text);
            }
        });
    }

    Timer {
        id: copiedTimer
        interval: 1100
        repeat: false
        onTriggered: clipboardPage.copiedId = ""
    }

    Flickable {
        id: clipboardFlick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: clipboardColumn.implicitHeight + 64
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: clipboardColumn
            readonly property int sideMargin: 32
            x: Math.max(sideMargin, (clipboardFlick.width - width) / 2)
            y: sideMargin
            width: Math.min(960, Math.max(0, clipboardFlick.width - 2 * sideMargin))
            spacing: 20

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: qsTr("Clipboard")
                    font.pixelSize: 32
                    font.family: theme.displayFont
                }
                Item { Layout.fillWidth: true }
                Button {
                    id: clipboardRefreshButton
                    objectName: "clipboardRefreshButton"
                    text: qsTr("Refresh")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: Material.FullScale
                    onClicked: clipboardModel.refresh()
                }
                Button {
                    id: clipboardClearButton
                    objectName: "clipboardClearButton"
                    text: qsTr("Clear all")
                    flat: true
                    enabled: clipboardPage.historyEnabled && clipboardModel.rows.length > 0
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: Corners.key
                    onClicked: shell.confirm({
                        title: qsTr("Clear all clipboard history?"),
                        body: qsTr("This forgets every saved clip from this computer."),
                        acceptLabel: qsTr("Clear clipboard"),
                        accept: function() { clipboardModel.clear(); }
                    })
                }
            }

            Label {
                id: clipboardErrorLabel
                objectName: "clipboardErrorLabel"
                Layout.fillWidth: true
                visible: clipboardModel.error !== ""
                text: clipboardModel.error
                color: shell.danger
                wrapMode: Text.Wrap
                font.pixelSize: 12
            }

            TextField {
                id: clipboardSearchField
                objectName: "clipboardSearchField"
                visible: clipboardPage.historyEnabled
                Layout.fillWidth: true
                Layout.maximumWidth: 420
                placeholderText: qsTr("Search clipboard")
                Accessible.name: qsTr("Search clipboard")
                Material.roundedScale: Corners.control
                background: Rectangle {
                    implicitWidth: 120
                    implicitHeight: parent.Material.textFieldHeight
                    color: theme.background
                    border.width: 1
                    border.color: parent.activeFocus
                                   ? theme.accent
                                   : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                    radius: Corners.control
                }
                onTextEdited: clipboardPage.query = text
                onAccepted: clipboardPage.query = text
            }

            RowLayout {
                visible: clipboardPage.historyEnabled
                Layout.fillWidth: true
                spacing: 8

                Button {
                    id: clipboardFilterAll
                    objectName: "clipboardFilterAll"
                    text: qsTr("All")
                    Accessible.name: qsTr("All")
                    highlighted: clipboardPage.filter === "all"
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: Material.FullScale
                    onClicked: clipboardPage.filter = "all"
                }
                Button {
                    id: clipboardFilterKivi
                    objectName: "clipboardFilterKivi"
                    text: "Kivi"
                    Accessible.name: "Kivi"
                    highlighted: clipboardPage.filter === "kivi"
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: Material.FullScale
                    onClicked: clipboardPage.filter = "kivi"
                }
                Button {
                    id: clipboardFilterGeneral
                    objectName: "clipboardFilterGeneral"
                    text: qsTr("General")
                    Accessible.name: qsTr("General")
                    highlighted: clipboardPage.filter === "general"
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: Material.FullScale
                    onClicked: clipboardPage.filter = "general"
                }
            }

            Rectangle {
                id: clipboardSignedOutState
                objectName: "clipboardSignedOutState"
                visible: !accountModel.signedIn
                Layout.fillWidth: true
                implicitHeight: clipboardSignedOutContent.implicitHeight + 64
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Corners.panel

                ColumnLayout {
                    id: clipboardSignedOutContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 24
                    spacing: 10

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
                        text: qsTr("Sign in to manage clipboard history.")
                        font.pixelSize: 16
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Clipboard history is tied to your Sarvam account")
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                }
            }

            Rectangle {
                id: clipboardDisabledState
                objectName: "clipboardDisabledState"
                visible: accountModel.signedIn && !settingsModel.clipboardHistory
                Layout.fillWidth: true
                implicitHeight: clipboardDisabledContent.implicitHeight + 64
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Corners.panel

                ColumnLayout {
                    id: clipboardDisabledContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 24
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Clipboard history is off")
                        font.pixelSize: 18
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.maximumWidth: 420
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Turn on Clipboard history in Settings > Privacy & data to keep a searchable history of your dictations and copies.")
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                    Button {
                        id: clipboardOpenSettingsButton
                        objectName: "clipboardOpenSettingsButton"
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Open settings")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: Corners.control
                        onClicked: shell.page = 2
                    }
                }
            }

            Label {
                id: clipboardLoadingLabel
                objectName: "clipboardLoadingLabel"
                visible: clipboardPage.historyEnabled && clipboardModel.loading
                         && clipboardModel.rows.length === 0
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Loading clipboard…")
                color: shell.muted
                font.pixelSize: 13
            }

            Rectangle {
                id: clipboardEmptyState
                objectName: "clipboardEmptyState"
                visible: clipboardPage.historyEnabled && !clipboardModel.loading
                         && clipboardPage.filteredRows.length === 0 && clipboardModel.error === ""
                Layout.fillWidth: true
                implicitHeight: clipboardEmptyContent.implicitHeight + 64
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Corners.panel

                ColumnLayout {
                    id: clipboardEmptyContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 24
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        text: clipboardPage.query.trim().length > 0 || clipboardPage.filter !== "all"
                              ? qsTr("No matching clips")
                              : qsTr("Nothing here yet. Dictate or copy something.")
                    }
                    Label {
                        visible: clipboardPage.query.trim().length > 0 || clipboardPage.filter !== "all"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Try another search or choose All.")
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                    Button {
                        id: clipboardClearSearchButton
                        objectName: "clipboardClearSearchButton"
                        visible: clipboardPage.query.length > 0
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Clear search")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: Material.FullScale
                        onClicked: {
                            clipboardSearchField.text = "";
                            clipboardPage.query = "";
                        }
                    }
                }
            }

            Repeater {
                id: clipboardRowsRepeater
                objectName: "clipboardRowsRepeater"
                model: clipboardPage.historyEnabled ? clipboardPage.filteredRows : []

                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        id: clipboardRowButton
                        objectName: "clipboardRowButton"
                        Layout.fillWidth: true
                        implicitHeight: clipboardRowContent.implicitHeight + 24
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: Corners.control
                        Accessible.name: qsTr("Copy clip: %1").arg(clipboardPage.clipboardPreview(modelData.text))
                        background: Rectangle {
                            color: theme.colors.surface1 || theme.background
                            border.color: theme.colors.border1 || theme.colors.selection
                            radius: Corners.control
                        }
                        contentItem: ColumnLayout {
                            id: clipboardRowContent
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            anchors.topMargin: 12
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: clipboardPage.clipboardPreview(modelData.text)
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                                font.pixelSize: 14
                                horizontalAlignment: Text.AlignLeft
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: modelData.source === "kivi" ? "Kivi"
                                          : modelData.source === "clubbed" ? qsTr("Kivi + clipboard")
                                          : qsTr("Clipboard")
                                    color: shell.muted
                                    font.pixelSize: 11
                                }
                                Item { Layout.fillWidth: true }
                                Label {
                                    objectName: "clipboardRowStatus"
                                    text: clipboardPage.copiedId === modelData.id
                                          ? qsTr("Copied")
                                          : clipboardPage.clipboardAge(modelData.createdAt)
                                    color: clipboardPage.copiedId === modelData.id
                                           ? (theme.colors.accentText || theme.accent)
                                           : shell.muted
                                    font.pixelSize: 11
                                }
                            }
                        }
                        onClicked: clipboardPage.copyRow(modelData)
                    }

                    Button {
                        id: clipboardForgetButton
                        objectName: "clipboardForgetButton"
                        text: qsTr("Forget")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: Corners.control
                        Accessible.name: qsTr("Forget clip: %1").arg(clipboardPage.clipboardPreview(modelData.text))
                        onClicked: clipboardPage.requestForget(modelData)
                    }
                }
            }
        }
    }
}
