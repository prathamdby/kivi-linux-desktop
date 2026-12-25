import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: shortcutsPage
    objectName: "shortcutsPage"
    required property var shell

    property string editingId: ""
    property int pendingSave: -1
    property string formError: ""

    function confirmDelete(id) {
        shell.confirm({
            title: qsTr("Delete this shortcut?"),
            body: qsTr("This removes the spoken shortcut from your Sarvam account."),
            acceptLabel: qsTr("Delete shortcut"),
            accept: function() {
                if (id === "")
                    return;
                if (shortcutsPage.editingId === id)
                    shortcutsPage.resetForm();
                shortcutsModel.deleteShortcut(id);
            }
        });
    }

    function resetForm() {
        editingId = "";
        shortcutTriggerField.text = "";
        shortcutReplacementField.text = "";
        shortcutDescriptionField.text = "";
        formError = "";
    }

    function beginEdit(shortcut) {
        editingId = shortcut.id || "";
        shortcutTriggerField.text = shortcut.trigger || "";
        shortcutReplacementField.text = shortcut.replacement || "";
        shortcutDescriptionField.text = shortcut.description || "";
        formError = "";
        shortcutsFlick.contentY = 0;
        shortcutTriggerField.forceActiveFocus();
    }

    function submitForm() {
        const trigger = shortcutTriggerField.text.trim();
        const replacement = shortcutReplacementField.text;
        const description = shortcutDescriptionField.text.trim();
        if (trigger.length === 0) {
            formError = qsTr("Say what you'd speak. The trigger can't be empty.");
            shortcutTriggerField.forceActiveFocus();
            return;
        }
        if (replacement.trim().length === 0) {
            formError = qsTr("add the text the trigger should expand to");
            shortcutReplacementField.forceActiveFocus();
            return;
        }
        if (editingId === "" && shortcutsModel.activeLimit > 0
                && shortcutsModel.activeCount >= shortcutsModel.activeLimit) {
            formError = qsTr("You've reached the limit of %1 active shortcuts. Delete one to add another.")
                    .arg(shortcutsModel.activeLimit);
            return;
        }
        formError = "";
        if (editingId !== "")
            pendingSave = shortcutsModel.updateShortcut(editingId, trigger, replacement, description);
        else
            pendingSave = shortcutsModel.createShortcut(trigger, replacement, description);
    }

    Connections {
        target: shortcutsModel
        function onRequestFinished(requestId, ok) {
            if (requestId !== shortcutsPage.pendingSave)
                return;
            shortcutsPage.pendingSave = -1;
            if (ok)
                shortcutsPage.resetForm();
        }
    }

    Flickable {
        id: shortcutsFlick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: shortcutsColumn.implicitHeight + 64
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: shortcutsColumn
            readonly property int sideMargin: 32
            x: Math.max(sideMargin, (shortcutsFlick.width - width) / 2)
            y: sideMargin
            width: Math.min(960, Math.max(0, shortcutsFlick.width - 2 * sideMargin))
            spacing: 20

            Label {
                text: qsTr("Spoken shortcuts")
                font.pixelSize: 32
                font.family: theme.displayFont
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Say a trigger and Kivi types the replacement.")
                color: shell.muted
                wrapMode: Text.Wrap
            }

            Rectangle {
                visible: !accountModel.signedIn
                Layout.fillWidth: true
                implicitHeight: signedOutShortcuts.implicitHeight + 48
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Corners.panel

                ColumnLayout {
                    id: signedOutShortcuts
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
                        text: qsTr("Sign in to manage spoken shortcuts.")
                        font.pixelSize: 16
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Your shortcuts stay on your Sarvam account.")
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
                    visible: shortcutsModel.error !== ""
                    Layout.fillWidth: true
                    implicitHeight: shortcutsErrorRow.implicitHeight + 20
                    color: "transparent"
                    border.color: shell.danger
                    radius: Corners.row

                    RowLayout {
                        id: shortcutsErrorRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 10
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Shortcut request failed: %1").arg(shortcutsModel.error)
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }
                        Button {
                            text: qsTr("Reload")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Material.FullScale
                            onClicked: shortcutsModel.refresh()
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: shortcutFormColumn.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Corners.dialog

                    ColumnLayout {
                        id: shortcutFormColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 12

                        Label {
                            text: shortcutsPage.editingId !== ""
                                  ? qsTr("Edit shortcut")
                                  : qsTr("Add a shortcut")
                            font.pixelSize: 16
                            font.family: theme.displayFont
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label {
                                text: qsTr("Trigger")
                                font.pixelSize: 13
                            }
                            TextField {
                                id: shortcutTriggerField
                                objectName: "shortcutTriggerField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("What you say")
                                maximumLength: 120
                                enabled: !shortcutsModel.loading
                                Accessible.name: qsTr("Trigger")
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
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label {
                                text: qsTr("Replacement")
                                font.pixelSize: 13
                            }
                            TextArea {
                                id: shortcutReplacementField
                                objectName: "shortcutReplacementField"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 86
                                placeholderText: qsTr("What Kivi types instead")
                                wrapMode: TextEdit.Wrap
                                enabled: !shortcutsModel.loading
                                Accessible.name: qsTr("Replacement")
                                Material.roundedScale: Corners.row
                                background: Rectangle {
                                    implicitWidth: 120
                                    implicitHeight: parent.Material.textFieldHeight
                                    color: theme.background
                                    border.width: 1
                                    border.color: parent.activeFocus
                                                   ? theme.accent
                                                   : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                    radius: Corners.row
                                }
                                Keys.onTabPressed: function(event) {
                                    nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason);
                                    event.accepted = true;
                                }
                                Keys.onBacktabPressed: function(event) {
                                    nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason);
                                    event.accepted = true;
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label {
                                text: qsTr("Description (optional)")
                                font.pixelSize: 13
                            }
                            TextField {
                                id: shortcutDescriptionField
                                objectName: "shortcutDescriptionField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Optional note")
                                maximumLength: 1000
                                enabled: !shortcutsModel.loading
                                Accessible.name: qsTr("Description (optional)")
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
                                onAccepted: shortcutsPage.submitForm()
                            }
                        }
                        Label {
                            visible: shortcutsPage.formError !== ""
                            Layout.fillWidth: true
                            text: shortcutsPage.formError
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                visible: shortcutsModel.activeLimit > 0
                                text: qsTr("%1 of %2 shortcuts used")
                                      .arg(shortcutsModel.activeCount)
                                      .arg(shortcutsModel.activeLimit)
                                color: shell.muted
                                font.pixelSize: 12
                            }
                            Button {
                                visible: shortcutsPage.editingId !== ""
                                text: qsTr("Cancel")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: Material.FullScale
                                onClicked: shortcutsPage.resetForm()
                            }
                            PrimaryButton {
                                id: shortcutSubmitButton
                                objectName: "shortcutSubmitButton"
                                text: shortcutsPage.editingId !== ""
                                      ? qsTr("Save changes")
                                      : qsTr("Add shortcut")
                                enabled: !shortcutsModel.loading
                                         && (shortcutsPage.editingId !== ""
                                             || shortcutsModel.activeLimit <= 0
                                             || shortcutsModel.activeCount < shortcutsModel.activeLimit)
                                onClicked: shortcutsPage.submitForm()
                            }
                        }
                        Label {
                            visible: shortcutsPage.editingId === ""
                                     && shortcutsModel.activeLimit > 0
                                     && shortcutsModel.activeCount >= shortcutsModel.activeLimit
                            Layout.fillWidth: true
                            text: qsTr("You've reached the limit of %1 active shortcuts. Delete one to add another.")
                                  .arg(shortcutsModel.activeLimit)
                            color: shell.muted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                    }
                }

                Label {
                    text: qsTr("Your shortcuts")
                    color: shell.muted
                    font.pixelSize: 13
                }
                Label {
                    visible: shortcutsModel.loading && shortcutsModel.items.length === 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Loading shortcuts…")
                    color: shell.muted
                    font.pixelSize: 13
                }
                ColumnLayout {
                    visible: !shortcutsModel.loading && shortcutsModel.items.length === 0
                             && shortcutsModel.error === ""
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("No spoken shortcuts yet")
                        font.pixelSize: 15
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Add a trigger and the text it should expand to above.")
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                }
                Repeater {
                    model: shortcutsModel.items
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: shortcutCardColumn.implicitHeight + 32
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        radius: Corners.row

                        ColumnLayout {
                            id: shortcutCardColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.trigger || ""
                                    font.pixelSize: 15
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    text: qsTr("Edit")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.control
                                    onClicked: shortcutsPage.beginEdit(modelData)
                                }
                                Button {
                                    text: qsTr("Delete")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.control
                                    onClicked: shortcutsPage.confirmDelete(modelData.id || "")
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.replacement || ""
                                color: theme.foreground
                                wrapMode: Text.Wrap
                                maximumLineCount: 4
                                elide: Text.ElideRight
                                font.pixelSize: 14
                            }
                            Label {
                                visible: (modelData.description || "") !== ""
                                Layout.fillWidth: true
                                text: modelData.description || ""
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: modelData.is_active === false
                                text: qsTr("Inactive")
                                color: shell.muted
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }
    }
}
