import QtQuick
import QtQuick.Controls

// "What do you do?"
Item {
    id: scene

    readonly property var roles: ["Developer", "Designer", "Writer or creator", "Student", "Teacher or researcher",
        "Founder", "Product manager", "Marketing", "Sales", "Customer support", "Work or business", "Consultant",
        "Healthcare", "Legal", "Something else"]
    property var selection: []
    property bool navigable: true

    signal next(var selection)
    signal backRequested()
    signal skipRequested()

    width: 1180
    height: 760

    function toggle(role) {
        selection = selection.includes(role) ? selection.filter(other => other !== role) : selection.concat(role);
    }

    Component.onCompleted: selection = selection.filter(role => roles.includes(role))

    StageText {
        objectName: "roleHeading"
        x: 120
        y: 80
        width: 940
        heading: true
        text: "What do you do?"
    }
    StageText {
        x: 120
        y: 152
        width: 940
        color: theme.colors.muted
        text: "Select all that fit. Kivi will learn how you work."
    }

    Grid {
        x: 154
        y: 212
        columns: 3
        columnSpacing: 16
        rowSpacing: 16

        Repeater {
            model: scene.roles

            Button {
                id: choice
                required property string modelData

                objectName: "role " + modelData
                width: 280
                height: 58
                checkable: true
                checked: scene.selection.includes(modelData)
                onClicked: scene.toggle(modelData)
                Keys.onReturnPressed: scene.toggle(modelData)
                Accessible.name: modelData
                background: Rectangle {
                    radius: height / 2
                    color: choice.checked ? theme.accent : theme.colors.surface2
                    border.width: choice.visualFocus ? 2 : 1
                    border.color: choice.visualFocus ? theme.foreground : theme.colors.border1
                }
                contentItem: Item {
                    Text {
                        x: 16
                        anchors.verticalCenter: parent.verticalCenter
                        text: choice.modelData
                        color: choice.checked ? theme.accentForeground : theme.foreground
                        font.pixelSize: 18
                    }
                    Rectangle {
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 18
                        radius: 9
                        color: "transparent"
                        border.width: 1
                        border.color: choice.checked ? theme.accentForeground : theme.colors.muted

                        Text {
                            anchors.centerIn: parent
                            visible: choice.checked
                            text: "✓"
                            color: theme.accentForeground
                            font.pixelSize: 12
                        }
                    }
                }
            }
        }
    }

    Bird {
        objectName: "roleBird"
        x: 939
        y: 563
        width: 92
        height: 110
    }

    ActionButton {
        objectName: "roleNext"
        x: 480
        y: 672
        text: "Continue"
        onClicked: scene.next(scene.roles.filter(role => scene.selection.includes(role)))
    }

    TextLink {
        objectName: "stageBack"
        Accessible.name: "← Back"
        x: 0
        y: 700
        width: 100
        height: 36
        enabled: scene.navigable
        text: "← Back"
        onClicked: scene.backRequested()
    }
    TextLink {
        objectName: "stageSkip"
        Accessible.name: "Skip for now"
        x: 1020
        y: 700
        width: 140
        height: 36
        enabled: scene.navigable
        text: "Skip for now"
        onClicked: scene.skipRequested()
    }
}
