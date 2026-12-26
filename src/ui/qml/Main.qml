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
    // The focused control decides which single-key shortcuts it keeps:
    // text fields, drop-downs, spin boxes and sliders keep every key, while
    // switches, check boxes and buttons keep only Space.
    readonly property string focusKind: {
        let item = win.activeFocusItem;
        while (item) {
            if (item instanceof TextInput || item instanceof TextEdit
                    || item instanceof ComboBox || item instanceof SpinBox || item instanceof Slider)
                return "editing";
            if (item instanceof Switch || item instanceof CheckBox || item instanceof Button
                    || item instanceof RadioButton || item instanceof ToolButton
                    || item instanceof RoundButton || item instanceof DelayButton)
                return "button";
            item = item.parent;
        }
        return "";
    }
    readonly property bool typing: win.focusKind === "editing"
    readonly property bool spaceTaken: win.focusKind === "button"
    property alias dictionary: dictionaryPage
    property int page: 0
    // Nothing is sent for an open page after a restarted service or a new sign-in, so it asks again.
    readonly property bool accountReady: serviceLink.connected && accountModel.signedIn
    onAccountReadyChanged: {
        // Later, because the account model announces a sign-in before the page models have heard of it.
        if (accountReady)
            Qt.callLater(win.loadPage);
    }
    onPageChanged: {
        win.contentItem.forceActiveFocus();
        win.loadPage();
    }

    function loadPage() {
        if (page === 2) {
            settingsModel.refreshAudioDevices();
            if (accountModel.signedIn) {
                privacyModel.refresh();
                usageModel.refresh();
            }
        } else if (page === 3)
            shortcutsModel.refresh();
        else if (page === 4)
            dictionaryModel.refresh();
        else if (page === 5)
            memoryModel.refresh();
        else if (page === 6)
            stylesModel.refresh();
        else if (page === 7)
            clipboardModel.refresh();
    }

    function primaryAction() {
        if (!accountModel.signedIn)
            return;
        if (recordModel.phase === "listening" || recordModel.phase === "connecting")
            recordModel.stopDictation();
        else if (recordModel.phase === "idle")
            recordModel.startDictation();
    }

    function indexOfValue(options, value) {
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === value)
                return i;
        }
        return 0;
    }

    function confirm(request) {
        confirmDialog.request = request;
        confirmDialog.open();
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing && !help.opened; onActivated: Qt.quit() }
    Shortcut {
        sequence: "Space"
        enabled: !win.typing && !win.spaceTaken && !help.opened && accountModel.signedIn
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
        target: accountModel
        function onChanged() {
            if (!accountModel.signedIn) {
                shortcutsPage.resetForm();
                dictionaryPage.resetForm();
            }
            if (win.page === 2 && accountModel.signedIn && !privacyModel.loaded && !privacyModel.loading)
                privacyModel.refresh();
            else if (win.page === 6 && accountModel.signedIn && !stylesModel.loaded && !stylesModel.loading)
                stylesModel.refresh();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: !win.typing
        onActivated: {
            if (help.opened)
                help.close();
            else
                recordModel.cancelDictation();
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
                // An older service that is finishing its work is shown and takes no commands.
                enabled: serviceLink.connected || !serviceLink.showing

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

    Rectangle {
        objectName: "outdatedBanner"
        visible: serviceLink.outdated
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 12
        z: 100
        implicitWidth: outdatedLabel.implicitWidth + 32
        implicitHeight: outdatedLabel.implicitHeight + 20
        color: theme.colors.surface1 || theme.background
        border.color: win.danger
        radius: Math.min(10, theme.radius)

        Label {
            id: outdatedLabel
            anchors.centerIn: parent
            text: qsTr("Kivi was updated. Close this window and open it again.")
            color: win.danger
            wrapMode: Text.Wrap
            font.pixelSize: 13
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
