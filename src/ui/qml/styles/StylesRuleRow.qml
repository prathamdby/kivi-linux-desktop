import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "stylesRuleRow-" + ruleId
    implicitWidth: 640
    implicitHeight: body.implicitHeight + (editing ? 0 : 12)
    radius: Math.min(10, Math.max(0, theme.radius))
    color: editing ? "transparent" : (confirming ? "transparent" : (hover.hovered ? (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                                                                                   : (theme.colors.surface1 || theme.background)))
    border.width: 0

    property string ruleId: ""
    property string ruleText: ""
    property string displayText: ""
    property string warning: ""
    property string warningCode: ""
    property bool locked: false
    property bool confirming: false
    property bool saving: false
    property bool editing: false
    property bool isNew: false
    property string draftText: ""
    property string placeholder: "Rule"
    property string editorMessage: ""
    property bool editorNeutral: false
    property string changedElsewhere: ""
    property string marksHelp: ""
    property var markedPhrases: []
    property bool saveEnabled: false
    property bool inherited: false
    property bool enabledRule: true
    property bool canToggle: true
    property string offLabel: ""
    property string rowError: ""
    property bool nameRuleText: true

    signal editRequested()
    signal deleteRequested()
    signal confirmDelete()
    signal cancelDelete()
    signal saveRequested()
    signal cancelEdit()
    signal draftEdited(string text)
    signal toggled(bool enabled)

    HoverHandler { id: hover }

    function insertNewline() {
        const at = field.cursorPosition
        field.insert(at, "\n")
        field.cursorPosition = at + 1
    }

    function trySave() {
        if (root.saveEnabled && !root.saving)
            root.saveRequested()
    }

    Accessible.role: editing || confirming || inherited ? Accessible.Pane : Accessible.Button
    Accessible.name: {
        const title = displayText.length > 0 ? displayText : ruleText
        if (warning.length > 0)
            return title + ". " + warning
        return title
    }

    ColumnLayout {
        id: body
        width: parent.width
        spacing: 0

        ColumnLayout {
            visible: root.editing
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            spacing: 0

            Label {
                objectName: "stylesRuleChangedElsewhere"
                visible: root.changedElsewhere.length > 0
                Layout.fillWidth: true
                Layout.bottomMargin: 10
                wrapMode: Text.Wrap
                text: "Changed on another device: " + root.changedElsewhere
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: field.implicitHeight + 16
                radius: Math.min(8, Math.max(0, theme.radius))
                color: theme.colors.surface1 || theme.background
                border.width: 1
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

                TextArea {
                    id: field
                    objectName: root.editing ? "stylesRuleEditorField" : "stylesRuleEditorField-idle"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 8
                    implicitHeight: Math.max(34, Math.min(220, contentHeight + 8))
                    wrapMode: TextArea.Wrap
                    selectByMouse: true
                    enabled: !root.saving
                    text: root.draftText
                    placeholderText: length > 0 ? "" : root.placeholder
                    placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    color: theme.foreground
                    font.pixelSize: 15
                    Accessible.name: root.isNew ? "New custom rule" : "Custom rule"
                    Accessible.description: root.marksHelp
                    background: Rectangle { color: "transparent" }
                    onTextChanged: {
                        if (root.editing && text !== root.draftText)
                            root.draftEdited(text)
                    }
                    Keys.onReturnPressed: function(event) {
                        event.accepted = true
                        if (event.modifiers & Qt.ShiftModifier)
                            root.insertNewline()
                        else
                            root.trySave()
                    }
                    Keys.onEnterPressed: function(event) {
                        event.accepted = true
                        if (event.modifiers & Qt.ShiftModifier)
                            root.insertNewline()
                        else
                            root.trySave()
                    }
                    Keys.onEscapePressed: function(event) {
                        if (root.saving)
                            return
                        event.accepted = true
                        root.cancelEdit()
                    }
                }
            }

            Row {
                visible: root.markedPhrases.length > 0
                Layout.fillWidth: true
                Layout.topMargin: 8
                spacing: 12
                Repeater {
                    model: root.markedPhrases
                    delegate: Label {
                        objectName: "stylesRuleMark-" + index
                        text: "\"" + (modelData.text || "") + "\""
                        color: modelData.unsafe ? (theme.colors.danger || theme.colors.error || theme.foreground)
                                                : (theme.colors.yellow || theme.colors.orange || theme.foreground)
                        font.pixelSize: 13
                        font.underline: true
                    }
                }
            }

            Label {
                objectName: "stylesRuleMarksHelp"
                visible: root.marksHelp.length > 0
                Layout.fillWidth: true
                Layout.topMargin: 6
                wrapMode: Text.Wrap
                text: root.marksHelp
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
                Accessible.ignored: true
            }

            StylesRuleFeedback {
                objectName: "stylesRuleEditorMessage"
                Layout.fillWidth: true
                Layout.topMargin: message.length > 0 ? 10 : 0
                text: root.editorMessage
                warningCode: ""
            }

            RowLayout {
                Layout.alignment: Qt.AlignRight
                Layout.topMargin: 10
                spacing: 8
                Button {
                    objectName: root.editing ? "stylesRuleCancel" : "stylesRuleCancel-idle"
                    implicitHeight: 32
                    flat: true
                    text: "Cancel"
                    enabled: !root.saving
                    Accessible.name: "Cancel"
                    Material.roundedScale: theme.radius
                    onClicked: root.cancelEdit()
                }
                Button {
                    objectName: root.editing ? "stylesRuleSave" : "stylesRuleSave-idle"
                    implicitHeight: 32
                    text: "Save"
                    enabled: root.saveEnabled && !root.saving
                    Accessible.name: "Save"
                    Material.background: theme.accent
                    Material.foreground: theme.accentForeground
                    Material.roundedScale: theme.radius
                    onClicked: root.trySave()
                    contentItem: Row {
                        spacing: 6
                        BusyIndicator {
                            visible: root.saving
                            running: root.saving
                            width: 12
                            height: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: "Save"
                            color: theme.accentForeground
                            font.pixelSize: 13
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
        }

        Rectangle {
            visible: root.confirming && !root.editing
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            implicitHeight: confirmRow.implicitHeight + 12
            radius: Math.min(10, Math.max(0, theme.radius))
            color: Qt.rgba(theme.colors.danger.r, theme.colors.danger.g, theme.colors.danger.b, 0.12)
            border.width: 1
            border.color: Qt.rgba(theme.colors.danger.r, theme.colors.danger.g, theme.colors.danger.b, 0.35)

            RowLayout {
                id: confirmRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 8
                Label {
                    objectName: "stylesRuleConfirmText"
                    Layout.fillWidth: true
                    text: root.displayText.length > 0 ? root.displayText : root.ruleText
                    color: theme.foreground
                    font.pixelSize: 15
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
                Button {
                    objectName: "stylesRuleConfirmDelete"
                    implicitWidth: 88
                    implicitHeight: 32
                    flat: true
                    padding: 8
                    enabled: !root.saving
                    text: "Delete"
                    Accessible.name: "Delete rule"
                    Accessible.description: root.ruleText
                    Material.foreground: theme.colors.danger
                    Material.roundedScale: theme.radius
                    onClicked: root.confirmDelete()
                    Keys.onEscapePressed: function(event) {
                        if (root.saving)
                            return
                        event.accepted = true
                        root.cancelDelete()
                    }
                    contentItem: Row {
                        spacing: 6
                        BusyIndicator {
                            visible: root.saving
                            running: root.saving
                            width: 12
                            height: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: "Delete"
                            color: theme.colors.danger
                            font.pixelSize: 13
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                Button {
                    id: confirmCancel
                    objectName: "stylesRuleCancelDelete"
                    implicitHeight: 32
                    flat: true
                    text: "Cancel"
                    enabled: !root.saving
                    Accessible.name: "Cancel"
                    Material.roundedScale: theme.radius
                    onClicked: root.cancelDelete()
                    Keys.onEscapePressed: function(event) {
                        if (root.saving)
                            return
                        event.accepted = true
                        root.cancelDelete()
                    }
                }
            }
        }

        RowLayout {
            visible: !root.editing && !root.confirming && !root.inherited
            Layout.fillWidth: true
            Layout.margins: 6
            Layout.leftMargin: 12
            spacing: 8

            Label {
                visible: root.warning.length > 0
                text: "!"
                color: theme.colors.danger || theme.colors.error || theme.foreground
                font.pixelSize: 13
                font.weight: Font.Bold
                Accessible.ignored: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Label {
                    objectName: (root.nameRuleText && !root.editing && !root.confirming && !root.inherited) ? "stylesRuleText" : ""
                    Layout.fillWidth: true
                    text: root.displayText.length > 0 ? root.displayText : root.ruleText
                    color: theme.foreground
                    font.pixelSize: 15
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                    TapHandler {
                        enabled: !root.locked
                        onTapped: root.editRequested()
                    }
                }
                StylesRuleFeedback {
                    objectName: "stylesRuleWarning"
                    Layout.fillWidth: true
                    warningCode: root.warningCode
                    text: root.warning
                    TapHandler {
                        enabled: !root.locked
                        onTapped: root.editRequested()
                    }
                }
            }

            Button {
                objectName: "stylesRuleEdit"
                implicitWidth: 28
                implicitHeight: 28
                flat: true
                text: "✎"
                enabled: !root.locked
                Accessible.name: "Edit rule"
                ToolTip.text: "Edit rule"
                ToolTip.visible: editHover.hovered
                HoverHandler { id: editHover }
                Material.roundedScale: theme.radius
                onClicked: root.editRequested()
            }
            Button {
                objectName: "stylesRuleDelete"
                implicitWidth: 28
                implicitHeight: 28
                flat: true
                text: "⌫"
                enabled: !root.locked
                Accessible.name: "Delete rule"
                ToolTip.text: "Delete rule"
                ToolTip.visible: deleteHover.hovered
                HoverHandler { id: deleteHover }
                Material.foreground: theme.colors.danger
                Material.roundedScale: theme.radius
                onClicked: root.deleteRequested()
            }
        }

        RowLayout {
            visible: root.inherited && !root.editing && !root.confirming
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                opacity: root.enabledRule ? 1 : 0.6
                Label {
                    objectName: "stylesInheritedText"
                    Layout.fillWidth: true
                    text: root.ruleText
                    color: theme.foreground
                    font.pixelSize: 14
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
                Label {
                    objectName: "stylesInheritedOff"
                    visible: !root.enabledRule && root.offLabel.length > 0
                    text: root.offLabel
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 13
                }
                StylesRuleFeedback {
                    objectName: "stylesInheritedError"
                    Layout.fillWidth: true
                    text: root.rowError
                }
            }
            Switch {
                objectName: "stylesRuleToggle"
                checked: root.enabledRule
                enabled: root.canToggle && !root.saving
                Accessible.name: root.ruleText
                Material.accent: theme.accent
                onToggled: {
                    const next = checked
                    checked = Qt.binding(function() { return root.enabledRule })
                    root.toggled(next)
                }
            }
        }
    }
}
