import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Dialog {
    id: confirmDialog
    objectName: "confirmDialog"
    required property var shell

    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    property bool clearAll: false
    property bool clipboardClearAll: false
    property bool clipboardForget: false
    property bool shortcutDelete: false
    property bool dictionaryDelete: false
    property bool memoryForget: false
    property bool privacyDelete: false
    property bool styleApply: false
    property string styleApplyAppBundleId: ""
    property string styleApplyAppName: ""
    property string styleApplyPersonaName: ""
    title: styleApply ? qsTr("Use across %1?").arg(styleApplyPersonaName)
                      : privacyDelete ? qsTr("Delete my dictation data?")
                         : dictionaryDelete ? qsTr("Delete this word?")
                           : memoryForget ? qsTr("Forget this memory?")
                           : shortcutDelete ? qsTr("Delete this shortcut?")
                           : clipboardClearAll ? qsTr("Clear all clipboard history?")
                           : clipboardForget ? qsTr("Forget this clip?")
                           : clearAll ? qsTr("Clear all history?") : qsTr("Delete this dictation?")
    Material.roundedScale: theme.radius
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
            text: confirmDialog.styleApply
                  ? qsTr("Kivi will copy %1's tone and custom rules to %2 and clear %1's own style. Apps in %2 will use them too. This can't be undone.")
                    .arg(confirmDialog.styleApplyAppName)
                    .arg(confirmDialog.styleApplyPersonaName)
                  : confirmDialog.privacyDelete
                    ? qsTr("Kivi schedules your dictation data for deletion from Sarvam's servers in 7 days. You can cancel until then.")
                    : confirmDialog.dictionaryDelete
                    ? qsTr("This removes the word and its taught pronunciations from your dictionary.")
                    : confirmDialog.memoryForget
                    ? qsTr("Kivi will stop using this memory. You can restore forgotten items from Memory.")
                    : confirmDialog.shortcutDelete
                      ? qsTr("This removes the spoken shortcut from your Sarvam account.")
                      : confirmDialog.clipboardClearAll
                        ? qsTr("This forgets every saved clip from this computer.")
                        : confirmDialog.clipboardForget
                          ? qsTr("This removes the clip from this computer.")
                          : confirmDialog.clearAll
                            ? qsTr("This removes every saved dictation from this computer.")
                            : qsTr("This removes the dictation from this computer.")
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
                text: confirmDialog.styleApply
                      ? qsTr("Use across %1").arg(confirmDialog.styleApplyPersonaName)
                      : confirmDialog.privacyDelete
                        ? qsTr("Confirm wipe in 7 days")
                        : confirmDialog.dictionaryDelete
                          ? qsTr("Delete word")
                          : confirmDialog.memoryForget
                          ? qsTr("Forget")
                          : confirmDialog.shortcutDelete
                            ? qsTr("Delete shortcut")
                            : confirmDialog.clipboardClearAll
                              ? qsTr("Clear clipboard")
                              : confirmDialog.clipboardForget
                                ? qsTr("Forget clip")
                                : confirmDialog.clearAll ? qsTr("Clear history") : qsTr("Delete dictation")
                onClicked: confirmDialog.accept()
            }
        }
    }
    onAccepted: {
        if (clipboardClearAll) {
            backend.clearClipboard();
        } else if (clipboardForget) {
            if (shell.pendingClipboardText !== "")
                backend.removeClipboardText(shell.pendingClipboardText);
            shell.pendingClipboardText = "";
        } else if (styleApply) {
            if (styleApplyAppBundleId !== "")
                backend.applyStyleAppToStyle(styleApplyAppBundleId);
        } else if (privacyDelete) {
            backend.scheduleDeletion();
        } else if (dictionaryDelete || memoryForget) {
            if (shell.pendingMemoryId !== "") {
                if (shell.dictionary.editingId === shell.pendingMemoryId)
                    shell.dictionary.resetForm();
                backend.deleteDictionaryTerm(shell.pendingMemoryId);
            }
            shell.pendingMemoryId = "";
        } else if (shortcutDelete) {
            if (shell.pendingShortcutId !== "") {
                if (shell.shortcuts.editingId === shell.pendingShortcutId)
                    shell.shortcuts.resetForm();
                backend.deleteShortcut(shell.pendingShortcutId);
            }
            shell.pendingShortcutId = "";
        } else if (clearAll) {
            backend.clearHistory();
            if (shell.history.searchText.length > 0)
                backend.searchHistory(shell.history.searchText);
        } else {
            if (shell.pendingDeleteId !== "")
                backend.deleteHistory(shell.pendingDeleteId);
            shell.pendingDeleteId = "";
            if (shell.history.searchText.length > 0)
                backend.searchHistory(shell.history.searchText);
        }
    }
    onClosed: {
        clipboardClearAll = false;
        clipboardForget = false;
        shell.pendingClipboardText = "";
        shortcutDelete = false;
        dictionaryDelete = false;
        memoryForget = false;
        privacyDelete = false;
        styleApply = false;
        styleApplyAppBundleId = "";
        styleApplyAppName = "";
        styleApplyPersonaName = "";
    }
}
