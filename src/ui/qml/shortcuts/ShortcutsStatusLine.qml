import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Item {
    id: root
    objectName: "shortcutsStatusLine"
    implicitWidth: 640
    implicitHeight: 40

    property string message: "We couldn’t load more shortcuts."
    property string retryObjectName: "ShortcutsPage.LoadMoreRetry"
    property bool loading: false

    signal retryRequested()

    RowLayout {
        anchors.fill: parent
        spacing: 8

        Item {
            visible: root.loading
            objectName: root.loading ? "ShortcutsPage.LoadingMore" : ""
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
            Layout.alignment: Qt.AlignVCenter
            BusyIndicator {
                anchors.fill: parent
                running: root.loading
            }
        }

        Label {
            visible: !root.loading
            objectName: "shortcutsStatusMessage"
            Layout.fillWidth: true
            text: root.message
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }

        Button {
            visible: !root.loading
            objectName: root.retryObjectName
            text: "Try again"
            flat: true
            Accessible.name: "Try again"
            onClicked: root.retryRequested()
        }
    }
}
