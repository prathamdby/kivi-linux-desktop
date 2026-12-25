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
    property var markRanges: []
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

    function caretRect(index) {
        const rect = field.positionToRectangle(index)
        if (rect && rect.height > 0)
            return rect
        const value = field.text || ""
        const before = value.slice(0, Math.max(0, Math.min(index, value.length)))
        const lines = before.split("\n")
        const line = lines.length - 1
        const lineHeight = metrics.lineSpacing > 0 ? metrics.lineSpacing : (metrics.height || 18)
        const width = metrics.averageCharacterWidth > 0 ? metrics.averageCharacterWidth : 8
        return {
            x: (field.leftPadding || 0) + (metrics.advanceWidth(lines[line] || "") || (lines[line] || "").length * width),
            y: (field.topPadding || 0) + line * lineHeight,
            width: width,
            height: metrics.height || 18
        }
    }

    function underlineSegments() {
        if (!root.editing || field.text !== root.draftText)
            return []
        const value = field.text || ""
        const ranges = root.markRanges || []
        const out = []
        for (let i = 0; i < ranges.length; ++i) {
            const range = ranges[i]
            if (!range)
                continue
            const start = range.start || 0
            const end = range.end || (start + (range.length || 0))
            if (end <= start || start < 0 || end > value.length)
                continue
            let top = -1
            let left = 0
            let right = 0
            let lineY = 0
            for (let j = start; j < end; ++j) {
                const ch = value.charAt(j)
                if (ch === "\n" || ch === "\r") {
                    if (top >= 0 && right > left)
                        out.push({ x: left, y: top, width: right - left, unsafe: !!range.unsafe })
                    top = -1
                    continue
                }
                const lead = caretRect(j)
                const trail = caretRect(j + 1)
                const x1 = Math.min(lead.x, trail.x)
                const x2 = Math.max(lead.x, trail.x, x1 + 1)
                if (top >= 0 && Math.abs(lead.y - lineY) > 0.5) {
                    if (right > left)
                        out.push({ x: left, y: top, width: right - left, unsafe: !!range.unsafe })
                    top = -1
                }
                if (top < 0) {
                    lineY = lead.y
                    top = Math.floor(lead.y + lead.height) - 2
                    left = x1
                    right = x2
                } else {
                    left = Math.min(left, x1)
                    right = Math.max(right, x2)
                }
            }
            if (top >= 0 && right > left)
                out.push({ x: left, y: top, width: right - left, unsafe: !!range.unsafe })
        }
        return out
    }

    function underlineCount() {
        return underlineSegments().length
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

                FontMetrics {
                    id: metrics
                    font: field.font
                }

                Item {
                    anchors.fill: field
                    z: 2
                    enabled: false
                    visible: root.editing
                    Repeater {
                        model: root.underlineSegments()
                        delegate: Item {
                            id: segment
                            required property var modelData
                            x: modelData.x
                            y: modelData.y
                            width: Math.max(1, modelData.width)
                            height: 2
                            readonly property color ink: modelData.unsafe
                                    ? (theme.colors.danger || theme.colors.error || theme.foreground)
                                    : (theme.colors.yellow || theme.colors.orange || theme.foreground)
                            Repeater {
                                model: Math.max(1, Math.ceil(segment.width / 3))
                                delegate: Rectangle {
                                    required property int index
                                    x: index * 3
                                    width: 1
                                    height: 2
                                    color: segment.ink
                                }
                            }
                        }
                    }
                }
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
                    id: saveButton
                    objectName: root.editing ? "stylesRuleSave" : "stylesRuleSave-idle"
                    implicitWidth: root.saving ? 88 : 72
                    implicitHeight: 32
                    leftPadding: 14
                    rightPadding: 14
                    text: "Save"
                    enabled: root.saveEnabled && !root.saving
                    Accessible.name: "Save"
                    Material.roundedScale: theme.radius
                    onClicked: root.trySave()
                    background: Rectangle {
                        objectName: root.editing ? "stylesRuleSaveFill" : ""
                        implicitWidth: 72
                        implicitHeight: 32
                        radius: Math.min(8, Math.max(0, theme.radius))
                        color: !saveButton.enabled
                               ? (theme.colors.sideRowSelected || theme.colors.border1)
                               : saveButton.down ? Qt.darker(theme.accent, 1.15) : theme.accent
                    }
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            BusyIndicator {
                                visible: root.saving
                                running: root.saving
                                width: 12
                                height: 12
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                objectName: root.editing ? "stylesRuleSaveLabel" : ""
                                text: "Save"
                                color: saveButton.enabled
                                       ? (theme.accentForeground || theme.background)
                                       : (theme.colors.muted || theme.foreground)
                                font.pixelSize: 13
                                anchors.verticalCenter: parent.verticalCenter
                            }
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
