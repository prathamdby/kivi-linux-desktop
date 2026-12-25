import QtQuick
import QtQuick.Controls
import "Languages.mjs" as Data

// One language field and the searchable list that drops from it. The list is
// part of the stage, so it scales with the page.
Item {
    id: picker

    property bool secondary: false
    property string value
    property string primary
    property bool open: false
    readonly property string slot: secondary ? "secondary" : "primary"

    signal chosen(string code)
    signal toggled()
    signal dismissed()

    width: 360
    height: 62

    Button {
        id: field
        objectName: picker.slot + "Language"
        anchors.fill: parent
        onClicked: picker.toggled()
        Keys.onReturnPressed: picker.toggled()
        Accessible.name: picker.secondary ? "Second language" : "Primary language"
        Accessible.description: Data.accessibleLabel(picker.value, picker.secondary)
        background: Rectangle {
            radius: Math.min(16, theme.radius + 8)
            color: theme.colors.surface2
            border.width: field.visualFocus || picker.open ? 2 : 1
            border.color: field.visualFocus || picker.open ? theme.accent : theme.colors.border1
        }
        contentItem: Item {
            Text {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: Data.displayLabel(picker.value, picker.secondary)
                color: theme.foreground
                font.pixelSize: 18
            }
            Text {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: "⌄"
                color: theme.colors.muted
                font.pixelSize: 18
            }
        }
    }

    Rectangle {
        objectName: "languageMenu"
        visible: picker.open
        y: 72
        width: 360
        height: 320
        radius: Math.min(16, theme.radius + 8)
        color: theme.colors.surface2
        border.width: 1
        border.color: theme.colors.border1
        onVisibleChanged: {
            if (!visible)
                return;
            search.clear();
            search.forceActiveFocus();
        }
        Keys.onEscapePressed: {
            picker.dismissed();
            field.forceActiveFocus();
        }

        TextField {
            id: search
            objectName: picker.slot + "Search"
            x: 10
            y: 8
            width: parent.width - 20
            height: 44
            placeholderText: "Search languages"
            Keys.onDownPressed: if (list.count) {
                list.currentIndex = 0;
                list.forceActiveFocus();
            }
        }
        ListView {
            id: list
            objectName: "languageList"
            x: 8
            y: 60
            width: parent.width - 16
            height: parent.height - 68
            clip: true
            spacing: 2
            keyNavigationEnabled: false
            boundsBehavior: Flickable.StopAtBounds
            model: picker.open ? Data.matches(picker.secondary, picker.primary, search.text) : []
            ScrollBar.vertical: ScrollBar {}

            function move(index) {
                currentIndex = Math.max(0, Math.min(count - 1, index));
                positionViewAtIndex(currentIndex, ListView.Contain);
            }

            Keys.onDownPressed: move(currentIndex + 1)
            Keys.onUpPressed: currentIndex > 0 ? move(currentIndex - 1) : search.forceActiveFocus()
            Keys.onReturnPressed: picker.chosen(model[currentIndex].code)
            Keys.onSpacePressed: picker.chosen(model[currentIndex].code)
            Keys.onPressed: event => {
                if (event.key !== Qt.Key_Home && event.key !== Qt.Key_End)
                    return;
                move(event.key === Qt.Key_Home ? 0 : count - 1);
                event.accepted = true;
            }

            delegate: ItemDelegate {
                id: option
                required property var modelData
                required property int index
                readonly property bool current: modelData.code === picker.value

                objectName: "language " + modelData.code
                width: ListView.view.width
                height: 42
                text: Data.optionLabel(modelData.code, picker.secondary)
                onClicked: picker.chosen(modelData.code)
                background: Rectangle {
                    radius: Math.min(8, theme.radius + 2)
                    color: option.current ? theme.colors.accentWash
                           : option.hovered || (list.activeFocus && list.currentIndex === option.index)
                             ? theme.colors.sideRowHover : "transparent"
                }
                contentItem: Item {
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: option.text
                        color: theme.foreground
                        font.pixelSize: 16
                    }
                    Text {
                        visible: option.current
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: "✓"
                        color: theme.accent
                        font.pixelSize: 16
                    }
                }
            }
        }
        StageText {
            objectName: picker.slot + "None"
            visible: list.count === 0
            y: 80
            width: parent.width
            color: theme.colors.muted
            font.pixelSize: 16
            text: "No languages found."
        }
    }
}
