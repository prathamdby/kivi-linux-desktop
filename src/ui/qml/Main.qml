import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "components"
import "pages"

ApplicationWindow {
    id: win
    width: 1080
    height: 720
    minimumWidth: 840
    minimumHeight: 560
    visible: true
    title: "Kivi"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color muted: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color danger: theme.colors.danger || theme.colors.red || "#c0392b"
    readonly property bool typing: recordPage.typing || historyPage.typing || settingsPage.typing
                                 || shortcutsPage.typing || dictionaryPage.typing || stylesPage.typing
                                 || clipboardPage.typing
    property alias confirmation: confirmDialog
    property alias history: historyPage
    property alias shortcuts: shortcutsPage
    property alias dictionary: dictionaryPage
    property int page: 0
    onPageChanged: {
        win.contentItem.forceActiveFocus();
        if (page === 2) {
            backend.refreshAudioDevices();
            if (backend.signedIn) {
                backend.refreshPrivacy();
                backend.refreshUsage();
            }
        } else if (page === 3)
            backend.refreshShortcuts();
        else if (page === 4 || page === 5)
            backend.refreshMemory();
        else if (page === 6)
            backend.refreshStyles();
        else if (page === 7)
            backend.refreshClipboard();
    }
    property string pendingDeleteId: ""
    property string pendingClipboardText: ""
    property string pendingShortcutId: ""
    property string pendingMemoryId: ""

    function primaryAction() {
        if (!backend.signedIn)
            return;
        if (backend.phase === "listening" || backend.phase === "connecting")
            backend.stopDictation();
        else if (backend.phase === "idle")
            backend.startDictation();
    }

    function indexOfValue(options, value) {
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === value)
                return i;
        }
        return 0;
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing && !help.opened; onActivated: Qt.quit() }
    Shortcut {
        sequence: "Space"
        enabled: !win.typing && !help.opened && backend.signedIn
        onActivated: win.primaryAction()
    }
    Shortcut { sequence: "1"; enabled: !win.typing && !help.opened; onActivated: win.page = 0 }
    Shortcut { sequence: "2"; enabled: !win.typing && !help.opened; onActivated: win.page = 1 }
    Shortcut { sequence: "3"; enabled: !win.typing && !help.opened; onActivated: win.page = 2 }
    Shortcut { sequence: "4"; enabled: !win.typing && !help.opened; onActivated: win.page = 3 }
    Shortcut { sequence: "5"; enabled: !win.typing && !help.opened; onActivated: win.page = 4 }
    Shortcut { sequence: "6"; enabled: !win.typing && !help.opened; onActivated: win.page = 5 }
    Shortcut { sequence: "7"; enabled: !win.typing && !help.opened; onActivated: win.page = 6 }
    Shortcut { sequence: "8"; enabled: !win.typing && !help.opened; onActivated: win.page = 7 }

    Connections {
        target: backend
        function onChanged() {
            if (!backend.signedIn) {
                shortcutsPage.resetForm();
                dictionaryPage.resetForm();
            }
            if (win.page === 2 && backend.signedIn && !backend.privacyLoaded && !backend.privacyLoading)
                backend.refreshPrivacy();
            else if (win.page === 6 && backend.signedIn && !backend.stylesLoaded && !backend.stylesLoading)
                backend.refreshStyles();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: !win.typing
        onActivated: {
            if (help.opened)
                help.close();
            else
                backend.cancelDictation();
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Sidebar {
                shell: win
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.page

                // Record
                RecordPage {
                    id: recordPage
                    shell: win
                }

                // History
                HistoryPage {
                    id: historyPage
                    shell: win
                }

                // Settings
                SettingsPage {
                    id: settingsPage
                    shell: win
                }

                // Shortcuts
                ShortcutsPage {
                    id: shortcutsPage
                    shell: win
                }

                // Dictionary
                DictionaryPage {
                    id: dictionaryPage
                    shell: win
                }

                // Memory
                MemoryPage {
                    id: memoryPage
                    shell: win
                }

                // Styles
                StylesPage {
                    id: stylesPage
                    shell: win
                }

                // Clipboard
                ClipboardPage {
                    id: clipboardPage
                    shell: win
                }
            }
        }
    }

    ShortcutHelp {
        id: help
        shell: win
    }

    ConfirmDialog {
        id: confirmDialog
        shell: win
    }
}
