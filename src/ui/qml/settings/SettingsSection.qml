import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: section

    property string title: ""
    property string note: ""
    default property alias rows: body.data

    Layout.fillWidth: true
    Layout.bottomMargin: 32
    spacing: 0

    Label {
        visible: section.title !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.bottomMargin: 4
        text: section.title
        color: theme.foreground
        font.pixelSize: 15
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        Accessible.role: Accessible.Heading
        Accessible.name: section.title
    }

    ColumnLayout {
        id: body
        Layout.fillWidth: true
        spacing: 0
    }

    Label {
        visible: section.note !== ""
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.topMargin: 8
        text: section.note
        color: theme.colors.inkSecondary
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
}
