import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Dialog {
    id: confirmDialog
    objectName: "confirmDialog"
    required property var shell
    property var request: null
    property bool actionRan: false

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    title: confirmDialog.request && confirmDialog.request.title ? confirmDialog.request.title : ""
    Material.roundedScale: theme.radius
    // The title can name a style of the account's own.
    Component.onCompleted: header.textFormat = Text.PlainText
    background: Rectangle {
        color: theme.colors.surface1 || theme.background
        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
        border.width: 1
        radius: Math.min(14, theme.radius)
    }
    contentItem: ColumnLayout {
        spacing: 18
        implicitWidth: 400

        Label {
            id: confirmLabel
            Layout.fillWidth: true
            text: confirmDialog.request && confirmDialog.request.body ? confirmDialog.request.body : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: confirmDialog.reject()
            }
            PrimaryButton {
                id: confirmActionButton
                text: confirmDialog.request && confirmDialog.request.acceptLabel
                      ? confirmDialog.request.acceptLabel : ""
                onClicked: confirmDialog.accept()
            }
        }
    }
    onAccepted: {
        if (confirmDialog.actionRan)
            return;
        confirmDialog.actionRan = true;
        if (confirmDialog.request && typeof confirmDialog.request.accept === "function")
            confirmDialog.request.accept();
    }
    onClosed: {
        confirmDialog.request = null;
        confirmDialog.actionRan = false;
    }
}
