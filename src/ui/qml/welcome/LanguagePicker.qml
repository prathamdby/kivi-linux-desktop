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
    // Set for a device list. Left unset, this is the language page's picker.
    property var entries: null
    property string controlName: ""
    property string searchHint: "Search languages"
    property string emptyLabel: "No languages found."
    property string fieldAccessibleName: ""
    readonly property bool choosingDevices: entries !== null
    readonly property string slot: secondary ? "secondary" : "primary"
    readonly property string fieldName: controlName.length > 0 ? controlName : slot + "Language"

    signal chosen(string code)
    signal toggled()
    signal dismissed()

    function optionId(entry) {
        return choosingDevices ? entry.id : entry.code;
    }

    function entryName(id) {
        const found = (entries || []).find(entry => entry.id === id);
        if (found)
            return found.name;
        return entries && entries.length > 0 ? entries[0].name : "";
    }

    function choose(id) {
        chosen(id);
        field.forceActiveFocus();
    }

    function matches(query) {
        const needle = query.trim().toLowerCase();
        return (entries || []).filter(entry => needle.length === 0 || entry.name.toLowerCase().includes(needle));
    }

    width: 360
    height: 62

    Button {
        id: field
        objectName: picker.fieldName
        anchors.fill: parent
        onClicked: picker.toggled()
        Keys.onReturnPressed: picker.toggled()
        Accessible.name: picker.fieldAccessibleName.length > 0
                ? picker.fieldAccessibleName
                : (picker.secondary ? "Second language" : "Primary language")
        Accessible.description: picker.choosingDevices
                ? picker.entryName(picker.value)
                : Data.accessibleLabel(picker.value, picker.secondary)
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
                text: picker.choosingDevices
                      ? picker.entryName(picker.value)
                      : Data.displayLabel(picker.value, picker.secondary)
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
        property bool opened: false
        onVisibleChanged: {
            if (visible) {
                opened = true;
                search.clear();
                search.forceActiveFocus();
                return;
            }
            if (opened)
                field.forceActiveFocus();
            opened = false;
        }
        Keys.onEscapePressed: {
            picker.dismissed();
            field.forceActiveFocus();
        }

        TextField {
            id: search
            objectName: picker.choosingDevices ? picker.fieldName + "Search" : picker.slot + "Search"
            x: 10
            y: 8
            width: parent.width - 20
            height: 44
            placeholderText: picker.searchHint
            Keys.onDownPressed: if (list.count) {
                list.currentIndex = 0;
                list.forceActiveFocus();
            }
        }
        ListView {
            id: list
            objectName: picker.choosingDevices ? picker.fieldName + "List" : "languageList"
            x: 8
            y: 60
            width: parent.width - 16
            height: parent.height - 68
            clip: true
            spacing: 2
            keyNavigationEnabled: false
            boundsBehavior: Flickable.StopAtBounds
            model: !picker.open ? []
                   : picker.choosingDevices ? picker.matches(search.text)
                   : Data.matches(picker.secondary, picker.primary, search.text)
            ScrollBar.vertical: ScrollBar {}

            function move(index) {
                currentIndex = Math.max(0, Math.min(count - 1, index));
                positionViewAtIndex(currentIndex, ListView.Contain);
            }

            Keys.onDownPressed: move(currentIndex + 1)
            Keys.onUpPressed: currentIndex > 0 ? move(currentIndex - 1) : search.forceActiveFocus()
            Keys.onReturnPressed: picker.choose(picker.optionId(model[currentIndex]))
            Keys.onSpacePressed: picker.choose(picker.optionId(model[currentIndex]))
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
                readonly property string optionId: picker.optionId(modelData)
                readonly property bool current: optionId === picker.value

                objectName: (picker.choosingDevices ? "device " : "language ") + optionId
                width: ListView.view.width
                height: 42
                text: picker.choosingDevices ? modelData.name : Data.optionLabel(modelData.code, picker.secondary)
                onClicked: picker.choose(optionId)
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
            objectName: picker.choosingDevices ? picker.fieldName + "None" : picker.slot + "None"
            visible: list.count === 0
            y: 80
            width: parent.width
            color: theme.colors.muted
            font.pixelSize: 16
            text: picker.emptyLabel
        }
    }
}
