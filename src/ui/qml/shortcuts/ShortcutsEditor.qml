import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    objectName: "shortcutsEditor"
    implicitWidth: 540
    implicitHeight: content.implicitHeight + 40
    radius: Math.min(16, Math.max(0, theme.radius))
    color: theme.colors.surface1 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

    property bool isNew: true
    property string shortcutId: ""
    property string trigger: ""
    property string replacement: ""
    property string description: ""
    property string triggerNoteKind: "none"
    property string triggerNoteText: ""
    property string replacementCountText: ""
    property string saveError: ""
    property bool canSave: false
    property bool saving: false
    property bool showDescription: true
    property string titleOverride: ""
    function shortText(value, limit) {
        const parts = String(value || "").split(/[\s\u000b\u000c\u0085\u2028\u2029]+/).filter(function(part) {
            return part.length > 0;
        });
        const collapsed = parts.join(" ");
        if (collapsed.length <= limit)
            return collapsed;
        return collapsed.substring(0, Math.max(0, limit - 1)).trim() + "…";
    }
    readonly property string title: titleOverride.length > 0
                                     ? titleOverride
                                     : (trigger.trim().length > 0 ? shortText(trigger.trim(), 120)
                                                                   : (isNew ? "New shortcut" : "Shortcut"))
    readonly property bool triggerError: triggerNoteKind === "noletters" || triggerNoteKind === "duplicate"

    signal triggerEdited(string text)
    signal replacementEdited(string text)
    signal descriptionEdited(string text)
    signal saveRequested()
    signal deleteRequested()
    signal cancelRequested()
    signal closeRequested()
    signal openDuplicateRequested()
    signal focusTextRequested()

    Shortcut {
        sequences: ["Ctrl+Return", "Ctrl+Enter"]
        onActivated: if (root.canSave && !root.saving)
                         root.saveRequested()
    }
    Shortcut {
        sequences: ["Escape"]
        onActivated: root.cancelRequested()
    }

    ColumnLayout {
        id: content
        x: 20
        y: 20
        width: parent.width - 40
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                objectName: "shortcutsEditorTitle"
                Layout.fillWidth: true
                text: root.title
                color: theme.foreground
                font.pixelSize: 20
                font.family: theme.displayFont
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
                Accessible.name: root.title
            }
            Button {
                objectName: "shortcutsEditorClose"
                implicitWidth: 32
                implicitHeight: 32
                flat: true
                text: "×"
                Accessible.name: "Close"
                ToolTip.text: "Close"
                ToolTip.visible: hoverClose.hovered
                HoverHandler { id: hoverClose }
                Material.roundedScale: theme.radius
                onClicked: root.closeRequested()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: "Phrase"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            TextField {
                id: phraseField
                objectName: "shortcutsPhraseField"
                Layout.fillWidth: true
                Layout.topMargin: 6
                implicitHeight: 42
                placeholderText: length > 0 ? "" : "my sign-off"
                placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                text: root.trigger
                maximumLength: 120
                selectByMouse: true
                focus: root.isNew
                Accessible.name: "Phrase"
                Material.roundedScale: theme.radius
                onTextEdited: root.triggerEdited(text)
                Keys.onReturnPressed: function(event) {
                    if (event.modifiers & (Qt.AltModifier | Qt.ShiftModifier))
                        return;
                    event.accepted = true;
                    if (root.canSave && !root.saving)
                        root.saveRequested();
                    else if (root.replacement.trim().length === 0)
                        root.focusTextRequested();
                }
                Keys.onEnterPressed: function(event) {
                    if (event.modifiers & (Qt.AltModifier | Qt.ShiftModifier))
                        return;
                    event.accepted = true;
                    if (root.canSave && !root.saving)
                        root.saveRequested();
                    else if (root.replacement.trim().length === 0)
                        root.focusTextRequested();
                }
                background: Rectangle {
                    radius: Math.min(8, Math.max(0, theme.radius))
                    color: theme.colors.surface2 || theme.background
                    border.width: 1
                    border.color: root.triggerError
                                  ? (theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent)
                                  : (phraseField.activeFocus ? theme.accent
                                                             : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection))
                }
            }
            Label {
                objectName: "shortcutsTriggerNote"
                Layout.fillWidth: true
                visible: root.triggerNoteText.length > 0
                text: root.triggerNoteText
                color: root.triggerError
                       ? (theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent)
                       : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Accessible.name: root.triggerNoteText
            }
            Button {
                objectName: "shortcutsOpenDuplicate"
                visible: root.triggerNoteKind === "duplicate"
                implicitHeight: 28
                flat: true
                text: "Open it"
                Accessible.name: "Open it"
                Material.roundedScale: theme.radius
                onClicked: root.openDuplicateRequested()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: "Text"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.topMargin: 6
                Layout.preferredHeight: Math.max(120, Math.min(220, textArea.implicitHeight + 12))
                clip: true
                TextArea {
                    id: textArea
                    objectName: "shortcutsTextField"
                    placeholderText: length > 0 ? "" : "Warm regards,\nPranav"
                    placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    text: root.replacement
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    Accessible.name: "Text"
                    color: theme.foreground
                    onTextEdited: root.replacementEdited(text)
                    background: Rectangle {
                        radius: Math.min(8, Math.max(0, theme.radius))
                        color: theme.colors.surface2 || theme.background
                        border.width: 1
                        border.color: textArea.activeFocus ? theme.accent
                                                           : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
                    }
                }
            }
            Label {
                objectName: "shortcutsTextCount"
                Layout.fillWidth: true
                visible: root.replacementCountText.length > 0
                text: root.replacementCountText
                color: root.replacementCountText.indexOf("most") >= 0
                       ? (theme.colors.warning || theme.colors.danger || theme.accent)
                       : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Accessible.name: root.replacementCountText
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: root.showDescription
            Label {
                text: "Description (optional)"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            TextField {
                id: descriptionField
                objectName: "shortcutsDescriptionField"
                Layout.fillWidth: true
                Layout.topMargin: 6
                implicitHeight: 42
                placeholderText: length > 0 ? "" : "Optional note"
                placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                text: root.description
                maximumLength: 1000
                selectByMouse: true
                Accessible.name: "Description (optional)"
                onTextEdited: root.descriptionEdited(text)
                background: Rectangle {
                    radius: Math.min(8, Math.max(0, theme.radius))
                    color: theme.colors.surface2 || theme.background
                    border.width: 1
                    border.color: descriptionField.activeFocus ? theme.accent
                                                               : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
                }
            }
        }

        Rectangle {
            objectName: "shortcutsSaveError"
            Layout.fillWidth: true
            visible: root.saveError.length > 0
            implicitHeight: errorLabel.implicitHeight + 18
            radius: Math.min(8, theme.radius)
            color: theme.colors.surface2 || theme.background
            border.width: 1
            border.color: theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent
            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.saveError
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8
                Label {
                    text: "⚠"
                    color: theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent
                    font.pixelSize: 14
                }
                Label {
                    id: errorLabel
                    Layout.fillWidth: true
                    text: root.saveError
                    color: theme.colors.danger || theme.colors.red || theme.colors.warning || theme.accent
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Button {
                objectName: "shortcutsDeleteButton"
                visible: !root.isNew
                implicitHeight: 36
                flat: true
                text: "Delete"
                Accessible.name: "Delete"
                ToolTip.text: "Delete shortcut"
                ToolTip.visible: hoverDelete.hovered
                HoverHandler { id: hoverDelete }
                Material.roundedScale: theme.radius
                onClicked: root.deleteRequested()
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "shortcutsCancelButton"
                implicitHeight: 36
                flat: true
                text: "Cancel"
                Accessible.name: "Cancel"
                Material.roundedScale: theme.radius
                onClicked: root.cancelRequested()
            }
            Button {
                objectName: "shortcutsSaveButton"
                implicitHeight: 36
                enabled: root.canSave && !root.saving
                text: root.isNew ? "Add shortcut" : "Save"
                Accessible.name: root.isNew ? "Add shortcut" : "Save"
                ToolTip.text: (root.isNew ? "Add shortcut" : "Save") + "\nCtrl+Enter"
                ToolTip.visible: hoverSave.hovered
                HoverHandler { id: hoverSave }
                Material.roundedScale: theme.radius
                onClicked: if (root.canSave && !root.saving) root.saveRequested()
                contentItem: Label {
                    text: root.saving ? "Saving…" : (root.isNew ? "Add shortcut" : "Save")
                    color: parent.enabled ? "#ffffff" : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: Math.min(10, Math.max(0, theme.radius))
                    color: parent.enabled ? (theme.accent || theme.colors.accent)
                                          : (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                    border.width: parent.enabled ? 0 : 1
                    border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
                }
            }
        }
    }
}
