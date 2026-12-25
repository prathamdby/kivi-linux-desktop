import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: root
    objectName: "historyPager"
    implicitWidth: 360
    implicitHeight: pageError.length > 0 ? 76 : 44

    property bool newer: false
    property bool loading: false
    property string pageError: ""
    signal pagerClicked()
    signal retryRequested()

    ColumnLayout {
        anchors.fill: parent
        spacing: 4

        Button {
            objectName: "historyPagerButton"
            Layout.alignment: Qt.AlignHCenter
            implicitHeight: 36
            enabled: !root.loading
            text: root.newer ? "Show newer" : "Show more"
            Accessible.name: text
            Material.roundedScale: theme.radius
            onClicked: root.pagerClicked()
        }

        RowLayout {
            objectName: "historyPagerErrorRow"
            visible: root.pageError.length > 0
            Layout.alignment: Qt.AlignHCenter
            spacing: 8
            Label {
                objectName: "historyPagerError"
                text: root.pageError
                color: theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent
                font.pixelSize: 12
            }
            Button {
                objectName: "historyPagerRetry"
                implicitHeight: 28
                flat: true
                text: "Retry"
                Accessible.name: "Retry"
                Material.roundedScale: theme.radius
                onClicked: root.retryRequested()
            }
        }
    }
}
