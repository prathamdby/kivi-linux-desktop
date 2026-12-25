import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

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
    readonly property var planUsage: backend.planUsage
    readonly property bool dictating: backend.phase === "connecting" || backend.phase === "listening"
                                      || backend.phase === "finishing"
    readonly property color muted: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
    readonly property color danger: theme.colors.danger || theme.colors.red || "#c0392b"
    readonly property bool typing: emailField.activeFocus || codeField.activeFocus
                                 || passwordField.activeFocus || microphoneBox.activeFocus
                                 || historySearchField.activeFocus || idleTimeoutSpin.activeFocus
                                 || pillVisibilityBox.activeFocus || pillPositionBox.activeFocus
                                 || pillSizeSlider.activeFocus || soundsSwitch.activeFocus
                                 || shortcutTriggerField.activeFocus || shortcutReplacementField.activeFocus
                                 || shortcutDescriptionField.activeFocus
                                 || dictionaryWordField.activeFocus || dictionaryNoteField.activeFocus
                                 || dictionaryAliasField.activeFocus || styleAppSearchField.activeFocus
                                 || styleRuleField.activeFocus || clipboardSearchField.activeFocus
                                 || voiceSendTriggerField.activeFocus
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
    property bool usePassword: true
    property string pendingDeleteId: ""
    property string pendingClipboardText: ""
    property string pendingShortcutId: ""
    property string pendingMemoryId: ""
    property string styleAppQuery: ""
    property var languageOptions: [
        { label: qsTr("Auto-detect"), value: "" },
        { label: "English", value: "en-IN" },
        { label: "हिन्दी", value: "hi-IN" },
        { label: "தமிழ்", value: "ta-IN" },
        { label: "తెలుగు", value: "te-IN" },
        { label: "বাংলা", value: "bn-IN" },
        { label: "ಕನ್ನಡ", value: "kn-IN" },
        { label: "मराठी", value: "mr-IN" },
        { label: "ગુજરાતી", value: "gu-IN" },
        { label: "മലയാളം", value: "ml-IN" },
        { label: "ਪੰਜਾਬੀ", value: "pa-IN" },
        { label: "ଓଡ଼ିଆ", value: "or-IN" }
    ]
    property var styleOptions: [
        { label: qsTr("Account default"), value: "" },
        { label: qsTr("Verbatim"), value: "verbatim" },
        { label: qsTr("Casual"), value: "casual" },
        { label: qsTr("Formal"), value: "formal" },
        { label: qsTr("Transliteration"), value: "transliteration" }
    ]
    property var appearanceOptions: [
        { label: qsTr("System"), value: "system" },
        { label: qsTr("Light"), value: "light" },
        { label: qsTr("Dark"), value: "dark" }
    ]
    property var pillVisibilityOptions: [
        { label: qsTr("Always"), value: "show" },
        { label: qsTr("While talking"), value: "auto" },
        { label: qsTr("Never"), value: "hide" }
    ]
    property var pillPositionOptions: [
        { label: qsTr("Top center"), value: "top" },
        { label: qsTr("Bottom center"), value: "bottom" }
    ]
    property var audioWhenDictatingOptions: [
        { label: qsTr("Keep playing"), value: "keepPlaying" },
        { label: qsTr("Lower"), value: "lower" },
        { label: qsTr("Mute"), value: "mute" },
        { label: qsTr("Pause"), value: "pause" },
        { label: qsTr("Muffle"), value: "muffle" }
    ]
    property var dictionaryCategoryOptions: [
        { label: qsTr("People"), value: "people" },
        { label: qsTr("Entities"), value: "entities" },
        { label: qsTr("Slang & acronyms"), value: "slang_and_acronyms" },
        { label: qsTr("Technical terms"), value: "technical_terms" },
        { label: qsTr("Places"), value: "places" },
        { label: qsTr("Contact details"), value: "contact_details" },
        { label: qsTr("Other"), value: "other" }
    ]

    function categoryLabel(value) {
        const index = win.indexOfValue(win.dictionaryCategoryOptions, value);
        return win.dictionaryCategoryOptions[index].label;
    }

    function primaryAction() {
        if (!backend.signedIn)
            return;
        if (backend.phase === "listening" || backend.phase === "connecting")
            backend.stopDictation();
        else if (backend.phase === "idle")
            backend.startDictation();
    }

    function audioDeviceIndex(name) {
        const devices = backend.audioDevices;
        for (let i = 0; i < devices.length; ++i) {
            if (devices[i].name === name)
                return i;
        }
        return 0;
    }

    function indexOfValue(options, value) {
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === value)
                return i;
        }
        return 0;
    }

    function formatWhen(iso) {
        // Reading the language re-evaluates the date format on a language switch.
        const date = new Date(iso);
        if (isNaN(date.getTime()))
            return iso + "";
        const formatted = Qt.locale().toString(date, "MMM d, HH:mm");
        return translator.language ? formatted : formatted;
    }

    function formatDay(iso) {
        const date = new Date(iso);
        if (isNaN(date.getTime()))
            return iso + "";
        return Qt.locale().toString(date, "MMM d, yyyy");
    }

    function clipboardPreview(text) {
        const trimmed = (text || "").trim();
        if (trimmed.length <= 500)
            return trimmed;
        let cut = 500;
        const code = trimmed.charCodeAt(cut - 1);
        if (code >= 0xD800 && code <= 0xDBFF)
            cut -= 1;
        return trimmed.slice(0, cut) + "…";
    }

    function clipboardAge(iso) {
        const date = new Date(iso);
        if (isNaN(date.getTime()))
            return "";
        const minutes = Math.floor((Date.now() - date.getTime()) / 60000);
        if (minutes < 1)
            return qsTr("now");
        if (minutes < 60)
            return qsTr("%1m").arg(minutes);
        const hours = Math.floor(minutes / 60);
        if (hours < 24)
            return qsTr("%1h").arg(hours);
        return qsTr("%1d").arg(Math.floor(hours / 24));
    }

    function clipboardRowsFor(filter, query) {
        const source = backend.clipboardRows || [];
        const needle = (query || "").trim().toLowerCase();
        const result = [];
        for (let i = 0; i < source.length; ++i) {
            const row = source[i];
            if (!row)
                continue;
            const kind = row.source || "general";
            if (filter !== "all" && kind !== filter && kind !== "clubbed")
                continue;
            if (needle !== "" && (row.text || "").toLowerCase().indexOf(needle) < 0)
                continue;
            result.push(row);
        }
        return result;
    }

    function stylePersonaOptions() {
        const options = [];
        for (let i = 0; i < backend.stylesPersonas.length; ++i) {
            const persona = backend.stylesPersonas[i];
            options.push({ label: persona.displayName, value: persona.slug });
        }
        return options;
    }

    function filteredStyleApps() {
        const query = win.styleAppQuery.trim().toLowerCase();
        if (query === "")
            return backend.stylesApps;
        const result = [];
        for (let i = 0; i < backend.stylesApps.length; ++i) {
            const app = backend.stylesApps[i];
            if ((app.name || "").toLowerCase().indexOf(query) >= 0
                    || (app.bundleId || "").toLowerCase().indexOf(query) >= 0)
                result.push(app);
        }
        return result;
    }

    function styleCardName(card) {
        if (card === "formal")
            return qsTr("Formal");
        if (card === "custom")
            return qsTr("Custom");
        return qsTr("Standard");
    }

    function styleAppToneOptions(personaCard) {
        return [
            { label: qsTr("Inherited (%1)").arg(win.styleCardName(personaCard || "standard")), value: "" },
            { label: qsTr("Standard"), value: "standard" },
            { label: qsTr("Formal"), value: "formal" },
            { label: qsTr("Custom"), value: "custom" }
        ];
    }

    function styleAppByBundleId(bundleId) {
        for (let i = 0; i < backend.stylesApps.length; ++i) {
            const app = backend.stylesApps[i];
            if ((app.bundleId || "").toLowerCase() === (bundleId || "").toLowerCase())
                return app;
        }
        return null;
    }

    function styleAppPersonaName(app) {
        return (app && (app.personaName || app.personaSlug)) || qsTr("Other Apps");
    }

    function styleAppOwnSummary(app) {
        if (!app)
            return "";
        const personaName = win.styleAppPersonaName(app);
        if (app.hasOwnStyle !== true) {
            return qsTr("Uses %1 settings (%2)")
                    .arg(personaName)
                    .arg(win.styleCardName(app.personaCard || "standard"));
        }
        const parts = [];
        if (app.overrideCard)
            parts.push(qsTr("Own tone: %1").arg(win.styleCardName(app.overrideCard)));
        else
            parts.push(qsTr("Inherited tone: %1").arg(win.styleCardName(app.personaCard || "standard")));
        const ownRules = (app.rules || []).length;
        if (ownRules === 1)
            parts.push(qsTr("1 custom rule"));
        else if (ownRules > 1)
            parts.push(qsTr("%1 custom rules").arg(ownRules));
        const excluded = (app.excludedRuleIds || []).length;
        if (excluded > 0)
            parts.push(qsTr("Inherited rules off: %1").arg(excluded));
        return parts.join(" · ");
    }

    function styleRuleScopeOptions() {
        const options = [{
            label: qsTr("Every app"),
            name: qsTr("Every app"),
            value: "everywhere",
            scope: "everywhere",
            id: "",
            description: qsTr("Describe how Kivi should write in every app"),
            rules: backend.stylesEverywhereRules,
            revision: backend.stylesEverywhereRulesRevision
        }];
        for (let i = 0; i < backend.stylesPersonas.length; ++i) {
            const persona = backend.stylesPersonas[i];
            const name = persona.displayName || persona.slug || "";
            options.push({
                label: qsTr("%1 style").arg(name),
                name: name,
                value: "persona:" + persona.slug,
                scope: "persona",
                id: persona.slug,
                description: qsTr("Describe how Kivi should write in every app for the %1 style").arg(name),
                rules: persona.rules || [],
                revision: persona.rulesRevision || 0
            });
        }
        for (let i = 0; i < backend.stylesApps.length; ++i) {
            const app = backend.stylesApps[i];
            const name = app.name || app.bundleId || "";
            options.push({
                label: qsTr("App: %1").arg(name),
                name: name,
                value: "app:" + app.bundleId,
                scope: "app",
                id: app.bundleId,
                description: qsTr("Describe how Kivi should write in %1 for this app only").arg(name),
                rules: app.rules || [],
                revision: app.rulesRevision || 0
            });
        }
        return options;
    }

    function findStyleRuleScope(key) {
        const options = win.styleRuleScopeOptions();
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === key)
                return options[i];
        }
        return options[0];
    }

    function styleInheritedRules(bundleId) {
        const app = win.styleAppByBundleId(bundleId);
        if (!app)
            return [];
        const excluded = stylesPage.inheritedOverrides[bundleId] !== undefined
                ? stylesPage.inheritedOverrides[bundleId]
                : (app.excludedRuleIds || []);
        const result = [];
        const addRules = function(personaSlug, source) {
            for (let i = 0; i < backend.stylesPersonas.length; ++i) {
                const persona = backend.stylesPersonas[i];
                if ((persona.slug || "").toLowerCase() !== (personaSlug || "").toLowerCase())
                    continue;
                const rules = persona.rules || [];
                for (let j = 0; j < rules.length; ++j) {
                    const rule = rules[j];
                    let duplicate = false;
                    for (let k = 0; k < result.length; ++k) {
                        if (result[k].id === rule.id) {
                            duplicate = true;
                            break;
                        }
                    }
                    if (duplicate)
                        continue;
                    result.push({
                        id: rule.id || "",
                        text: rule.text || "",
                        source: source,
                        excluded: excluded.indexOf(rule.id) >= 0
                    });
                }
                break;
            }
        };
        if (app.personaSlug && app.personaSlug !== "global")
            addRules(app.personaSlug, app.personaName || app.personaSlug);
        addRules("global", qsTr("Other Apps"));
        return result;
    }

    function setStyleInheritedRule(bundleId, ruleId, enabled) {
        const app = win.styleAppByBundleId(bundleId);
        if (!app)
            return;
        const current = (stylesPage.inheritedOverrides[bundleId] !== undefined
                         ? stylesPage.inheritedOverrides[bundleId]
                         : (app.excludedRuleIds || [])).slice();
        const next = [];
        for (let i = 0; i < current.length; ++i) {
            if (current[i] !== ruleId)
                next.push(current[i]);
        }
        if (!enabled)
            next.push(ruleId);
        const updated = Object.assign({}, stylesPage.inheritedOverrides);
        updated[bundleId] = next;
        stylesPage.inheritedOverrides = updated;
        backend.setStyleInheritedRule(bundleId, ruleId, enabled);
    }

    function orgPolicyCaption(canEdit, zdr) {
        if (backend.privacyLoading && !backend.privacyLoaded)
            return qsTr("Loading organization policy…");
        if (!backend.orgRoleKnown)
            return qsTr("Organization permissions couldn't be verified. Try opening this page again.");
        if (!backend.orgPolicyKnown)
            return qsTr("Organization policy couldn't be verified. Reopen this page before relying on this setting.");
        if (!canEdit)
            return qsTr("Set by your organization. Only an owner can change this.");
        return zdr ? qsTr("Keeps new history and learned memory on each team member's device.")
                   : qsTr("Applies to everyone in this team.");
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

            Rectangle {
                Layout.preferredWidth: 248
                Layout.fillHeight: true
                color: theme.colors.sideBackground || theme.background

                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: theme.colors.hairline || theme.colors.border1
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    anchors.topMargin: 16
                    anchors.bottomMargin: 16
                    spacing: 4

                    Image {
                        Layout.preferredWidth: 51
                        Layout.preferredHeight: 26
                        Layout.leftMargin: 4
                        Layout.topMargin: 24
                        source: theme.light ? "qrc:/brand/kivi-wordmark-light.svg" : "qrc:/brand/kivi-wordmark-dark.svg"
                        sourceSize.width: 102
                        sourceSize.height: 52
                        fillMode: Image.PreserveAspectFit
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        Layout.bottomMargin: 20
                        text: qsTr("you talk. kivi types.")
                        color: theme.colors.sideSecondary || win.muted
                        font.pixelSize: 12
                    }

                    Repeater {
                        model: [
                            { label: qsTr("record"), page: 0, name: "navRecord" },
                            { label: qsTr("history"), page: 1, name: "navHistory" },
                            { label: qsTr("settings"), page: 2, name: "navSettings" },
                            { label: qsTr("shortcuts"), page: 3, name: "navShortcuts" },
                            { label: qsTr("dictionary"), page: 4, name: "navDictionary" },
                            { label: qsTr("memory"), page: 5, name: "navMemory" },
                            { label: qsTr("styles"), page: 6, name: "navStyles" },
                            { label: qsTr("clipboard"), page: 7, name: "navClipboard" }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            objectName: modelData.name
                            Layout.fillWidth: true
                            implicitHeight: 36
                            radius: Math.min(8, theme.radius)
                            color: win.page === modelData.page
                                   ? (theme.colors.sideRowSelected || theme.colors.selection)
                                   : (navMouse.containsMouse
                                      ? (theme.colors.sideRowHover || theme.colors.surface2 || theme.background)
                                      : "transparent")

                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                verticalAlignment: Text.AlignVCenter
                                text: modelData.label
                                color: win.page === modelData.page
                                       ? (theme.colors.sideText || theme.foreground)
                                       : (theme.colors.sideSecondary || win.muted)
                                font.pixelSize: 14
                            }
                            MouseArea {
                                id: navMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: win.page = modelData.page
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    Button {
                        id: incognitoChip
                        objectName: "incognitoChip"
                        visible: backend.incognito
                        Layout.fillWidth: true
                        implicitHeight: 36
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Incognito · Turn off")
                        Material.roundedScale: theme.radius
                        background: Rectangle {
                            color: theme.colors.sideRowSelected || theme.colors.selection
                            radius: Math.min(8, theme.radius)
                        }
                        contentItem: Label {
                            text: incognitoChip.text
                            font: incognitoChip.font
                            color: theme.colors.sideText || theme.foreground
                            horizontalAlignment: Text.AlignLeft
                            verticalAlignment: Text.AlignVCenter
                            leftPadding: 10
                            rightPadding: 8
                            elide: Text.ElideRight
                        }
                        onClicked: backend.setIncognito(false)
                    }

                    Label {
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        text: backend.signedIn ? (backend.name !== "" ? backend.name : backend.email) : qsTr("Not signed in")
                        color: theme.colors.sideText || theme.foreground
                        elide: Text.ElideRight
                        font.pixelSize: 13
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Rectangle {
                            implicitWidth: 6
                            implicitHeight: 6
                            Layout.preferredWidth: 6
                            Layout.preferredHeight: 6
                            radius: 3
                            color: backend.connected
                                   ? (theme.colors.success || theme.colors.green || theme.accent)
                                   : (theme.colors.border2 || win.muted)
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.connected ? qsTr("service running")
                                  : backend.serviceFailed ? qsTr("service not running") : qsTr("starting service…")
                            color: theme.colors.sideSecondary || win.muted
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: backend.signedIn && backend.email !== ""
                        text: backend.email
                        color: theme.colors.sideSecondary || win.muted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    Item {
                        id: sidebarUsage
                        objectName: "sidebarUsage"
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        visible: backend.signedIn && backend.planUsage.loaded === true
                                 && backend.planUsage.capped === true
                        implicitHeight: sidebarUsageColumn.implicitHeight

                        ColumnLayout {
                            id: sidebarUsageColumn
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            spacing: 5

                            Label {
                                Layout.fillWidth: true
                                text: backend.planUsage.usageText || ""
                                color: theme.colors.sideSecondary || win.muted
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 4
                                radius: 2
                                color: theme.colors.border1 || theme.colors.selection
                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1, Number(backend.planUsage.fraction || 0)))
                                    height: parent.height
                                    radius: 2
                                    color: backend.planUsage.high === true
                                           ? (theme.colors.danger || theme.colors.error || theme.accent)
                                           : theme.accent
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: (backend.planUsage.resetLine || "") !== ""
                                text: backend.planUsage.resetLine || ""
                                color: theme.colors.sideSecondary || win.muted
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.page = 2
                        }
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.page

                // Record
                Item {
                    ColumnLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 32
                        anchors.rightMargin: 32
                        anchors.topMargin: win.height < 640 ? 16 : 32
                        anchors.bottomMargin: win.height < 640 ? 16 : 32
                        spacing: 24

                        Label {
                            objectName: "serviceStatus"
                            visible: !backend.connected
                            Layout.fillWidth: true
                            text: backend.serviceFailed
                                  ? qsTr("The Kivi service could not be started. Trying again…")
                                  : qsTr("Starting the Kivi service…")
                            color: backend.serviceFailed ? win.danger : win.muted
                            wrapMode: Text.Wrap
                            font.pixelSize: 15
                        }

                        Item {
                            visible: backend.connected && !backend.signedIn
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            Flickable {
                                id: signInFlick
                                anchors.fill: parent
                                clip: true
                                contentWidth: width
                                contentHeight: Math.max(height, signInContent.implicitHeight + 48)
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                ColumnLayout {
                                    id: signInContent
                                    x: Math.max(0, (signInFlick.width - width) / 2)
                                    y: Math.max(24, (signInFlick.height - implicitHeight) / 2)
                                    width: Math.min(signInFlick.width, 460)
                                    spacing: 14

                                Image {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 80
                                    Layout.preferredHeight: 41
                                    source: theme.light ? "qrc:/brand/kivi-wordmark-light.svg" : "qrc:/brand/kivi-wordmark-dark.svg"
                                    sourceSize.width: 160
                                    sourceSize.height: 82
                                    fillMode: Image.PreserveAspectFit
                                }
                                Label {
                                    objectName: "signInTitle"
                                    Layout.fillWidth: true
                                    text: qsTr("Sign in to Kivi")
                                    font.pixelSize: 36
                                    font.family: theme.displayFont
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Use your Sarvam account to dictate. Audio goes to Sarvam's dictation service.")
                                    wrapMode: Text.Wrap
                                    color: win.muted
                                }
                                Button {
                                    id: googleButton
                                    objectName: "googleSignInButton"
                                    Layout.fillWidth: true
                                    implicitHeight: 46
                                    text: backend.oauthPending ? qsTr("Opening Google…") : qsTr("Continue with Google")
                                    enabled: !backend.busy
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    opacity: googleButton.enabled ? 1.0 : 0.6
                                    onClicked: backend.signInWithGoogle()
                                    background: Rectangle {
                                        color: googleButton.hovered
                                               ? (theme.colors.sideRowHover || theme.colors.surface2)
                                               : (theme.colors.surface2 || theme.background)
                                        border.color: theme.colors.border2 || win.muted
                                        radius: Math.min(12, theme.radius)
                                    }
                                    contentItem: Item {
                                        RowLayout {
                                            anchors.centerIn: parent
                                            spacing: 9
                                            Image {
                                                source: "qrc:/brand/google.png"
                                                sourceSize.width: 38
                                                sourceSize.height: 39
                                                Layout.preferredWidth: 19
                                                Layout.preferredHeight: 19
                                                fillMode: Image.PreserveAspectFit
                                            }
                                            Label {
                                                text: googleButton.text
                                                font: googleButton.font
                                                color: theme.foreground
                                            }
                                        }
                                    }
                                }
                                Label {
                                    visible: backend.oauthPending
                                    Layout.fillWidth: true
                                    text: qsTr("Finish signing in in your browser. Waiting for Google…")
                                    color: win.muted
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    visible: backend.oauthPending
                                    Layout.alignment: Qt.AlignLeft
                                    flat: true
                                    text: qsTr("Cancel sign-in")
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.cancelGoogleSignIn()
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 2
                                    spacing: 10
                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 1
                                        color: theme.colors.hairline || theme.colors.border1
                                    }
                                    Label {
                                        text: qsTr("or")
                                        color: theme.colors.inkTertiary || win.muted
                                        font.pixelSize: 12
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 1
                                        color: theme.colors.hairline || theme.colors.border1
                                    }
                                }
                                    TextField {
                                        id: emailField
                                        objectName: "emailField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Email")
                                        Accessible.name: qsTr("Email")
                                    inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                                    enabled: !backend.busy
                                    Material.roundedScale: theme.radius
                                    onAccepted: {
                                        if (win.usePassword)
                                            backend.signInWithPassword(emailField.text, passwordField.text);
                                        else if (!backend.otpSent)
                                            backend.requestOtp(text);
                                        else
                                            codeField.forceActiveFocus();
                                    }
                                }
                                RowLayout {
                                    visible: backend.otpSent && !win.usePassword
                                    Layout.fillWidth: true
                                    spacing: 8

                                    TextField {
                                        id: codeField
                                        objectName: "codeField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("6-digit code")
                                        enabled: !backend.busy
                                        Material.roundedScale: theme.radius
                                        onAccepted: backend.submitOtp(text)
                                    }
                                    PrimaryButton {
                                        id: verifyButton
                                        objectName: "verifyButton"
                                        text: qsTr("Sign in")
                                        enabled: !backend.busy && codeField.text.length > 0
                                        onClicked: backend.submitOtp(codeField.text)
                                    }
                                }
                                    TextField {
                                        id: passwordField
                                        objectName: "passwordField"
                                        visible: win.usePassword
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Password")
                                        Accessible.name: qsTr("Password")
                                    echoMode: TextInput.Password
                                    enabled: !backend.busy
                                    Material.roundedScale: theme.radius
                                    onAccepted: backend.signInWithPassword(emailField.text, text)
                                }
                                PrimaryButton {
                                    id: signInButton
                                    objectName: "signInButton"
                                    Layout.fillWidth: true
                                    visible: win.usePassword || !backend.otpSent
                                    text: win.usePassword ? qsTr("Sign in") : qsTr("Send code")
                                    enabled: !backend.busy && emailField.text.length > 0
                                             && (!win.usePassword || passwordField.text.length > 0)
                                    onClicked: {
                                        if (win.usePassword)
                                            backend.signInWithPassword(emailField.text, passwordField.text);
                                        else
                                            backend.requestOtp(emailField.text);
                                    }
                                }
                                Button {
                                    Layout.alignment: Qt.AlignLeft
                                    flat: true
                                    text: win.usePassword ? qsTr("Use email code") : qsTr("Use password instead")
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: win.usePassword = !win.usePassword
                                }
                                Label {
                                    visible: backend.busy && !backend.oauthPending
                                    text: qsTr("Working…")
                                    color: win.muted
                                }
                                Rectangle {
                                    visible: backend.error !== ""
                                    Layout.fillWidth: true
                                    implicitHeight: signInError.implicitHeight + 20
                                    color: "transparent"
                                    border.color: win.danger
                                    radius: Math.min(4, theme.radius)

                                    RowLayout {
                                        id: signInError
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 10

                                        Label {
                                            Layout.fillWidth: true
                                            text: backend.error
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                        }
                                        Button {
                                            text: qsTr("Dismiss")
                                            flat: true
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.clearError()
                                        }
                                    }
                                }
                            }
                            }
                        }

                        Item {
                            visible: backend.connected && backend.signedIn
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            Flickable {
                                id: recordFlick
                                anchors.fill: parent
                                clip: true
                                contentWidth: width
                                contentHeight: Math.max(height, recordColumn.implicitHeight + 64)
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                ColumnLayout {
                                    id: recordColumn
                                    readonly property int sideMargin: 32
                                    x: Math.max(sideMargin, (recordFlick.width - width) / 2)
                                    y: sideMargin
                                    width: Math.min(1040, Math.max(0, recordFlick.width - 2 * sideMargin))
                                    height: Math.max(implicitHeight, recordFlick.height - 2 * sideMargin)
                                    spacing: 24

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label {
                                            text: qsTr("Record")
                                            font.pixelSize: 32
                                            font.family: theme.displayFont
                                        }
                                    }

                                    Rectangle {
                                        id: recordLimitCallout
                                        objectName: "recordLimitCallout"
                                        visible: backend.signedIn && backend.planUsage.limitReached === true
                                                 && (backend.planUsage.limitText || "") !== ""
                                        Layout.fillWidth: true
                                        implicitHeight: recordLimitText.implicitHeight + 24
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.danger || theme.colors.error || theme.accent
                                        radius: Math.min(10, theme.radius)

                                        Label {
                                            id: recordLimitText
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.margins: 12
                                            text: backend.planUsage.limitText || ""
                                            color: theme.colors.danger || theme.colors.error || theme.accent
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }
                                    }

                                    Rectangle {
                                        id: recordStage
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        Layout.minimumHeight: 320
                                        implicitHeight: recordStageContent.implicitHeight + 64
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                        radius: Math.min(16, theme.radius)

                                        GridLayout {
                                            id: recordStageContent
                                            anchors.fill: parent
                                            anchors.margins: 32
                                            columns: width >= 720 ? 2 : 1
                                            columnSpacing: 32
                                            rowSpacing: 24

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                Layout.preferredWidth: 420
                                                Layout.alignment: Qt.AlignVCenter
                                                spacing: 16

                                                Label {
                                                    objectName: "phaseLabel"
                                                    Layout.fillWidth: true
                                                    text: backend.phase === "connecting" ? qsTr("Connecting to Kivi…")
                                                          : backend.phase === "listening" ? qsTr("Listening…")
                                                          : backend.phase === "finishing" ? qsTr("Moving your words…")
                                                          : qsTr("Ready to dictate")
                                                    font.pixelSize: recordStage.width < 560 ? 34 : 40
                                                    font.family: theme.displayFont
                                                    wrapMode: Text.Wrap
                                                }
                                                Label {
                                                    visible: backend.phase === "idle"
                                                    Layout.fillWidth: true
                                                    text: qsTr("Say what you mean. Kivi types it into the app in front of you.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 14
                                                }
                                                RowLayout {
                                                    spacing: 12

                                                    PrimaryButton {
                                                        id: dictationButton
                                                        objectName: "dictationButton"
                                                        text: win.dictating ? qsTr("Stop") : qsTr("Start dictation")
                                                        implicitHeight: 44
                                                        enabled: backend.phase !== "finishing"
                                                        onClicked: win.primaryAction()
                                                    }
                                                    Button {
                                                        visible: win.dictating
                                                        implicitHeight: 44
                                                        flat: true
                                                        text: qsTr("Cancel")
                                                        enabled: backend.phase !== "finishing"
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.cancelDictation()
                                                    }
                                                }
                                                Flow {
                                                    Layout.fillWidth: true
                                                    visible: backend.phase === "idle"
                                                    spacing: 8

                                                    RowLayout {
                                                        spacing: 6
                                                        Keycap { label: "Alt" }
                                                        Keycap { label: "Space" }
                                                        Label {
                                                            text: qsTr("Toggle dictation in any app")
                                                            color: win.muted
                                                            font.pixelSize: 12
                                                        }
                                                    }
                                                    RowLayout {
                                                        spacing: 6
                                                        Keycap { label: "Right Alt" }
                                                        Label {
                                                            text: qsTr("Hold to talk in any app")
                                                            color: win.muted
                                                            font.pixelSize: 12
                                                        }
                                                    }
                                                }
                                            }

                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                Layout.minimumWidth: 280
                                                Layout.preferredWidth: 380
                                                Layout.minimumHeight: 180
                                                Layout.preferredHeight: 220
                                                color: theme.colors.background
                                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                                radius: Math.min(12, theme.radius)

                                                Label {
                                                    anchors.left: parent.left
                                                    anchors.top: parent.top
                                                    anchors.margins: 16
                                                    text: qsTr("Microphone")
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }

                                                RecordWave {
                                                    anchors.fill: parent
                                                    anchors.margins: 24
                                                    active: backend.phase === "connecting" || backend.phase === "listening"
                                                    frozen: backend.phase === "finishing"
                                                    level: backend.micLevel
                                                }
                                            }
                                        }
                                    }

                                    Rectangle {
                                        visible: backend.error !== ""
                                        Layout.fillWidth: true
                                        implicitHeight: recordError.implicitHeight + 24
                                        color: "transparent"
                                        border.color: win.danger
                                        radius: Math.min(8, theme.radius)

                                        RowLayout {
                                            id: recordError
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 12
                                            spacing: 10

                                            Label {
                                                Layout.fillWidth: true
                                                text: backend.error
                                                color: win.danger
                                                wrapMode: Text.Wrap
                                            }
                                            Button {
                                                text: qsTr("Dismiss")
                                                flat: true
                                                focusPolicy: Qt.NoFocus
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.clearError()
                                            }
                                        }
                                    }

                                    GridLayout {
                                        Layout.fillWidth: true
                                        visible: backend.partialText !== "" || backend.lastText !== "" || backend.outputWarning !== ""
                                        columns: backend.partialText !== "" && backend.lastText !== "" && width >= 720 ? 2 : 1
                                        columnSpacing: 24
                                        rowSpacing: 24

                                        Rectangle {
                                            visible: backend.partialText !== ""
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            implicitHeight: partialTextColumn.implicitHeight + 40
                                            color: theme.colors.surface1 || theme.background
                                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                            radius: Math.min(12, theme.radius)

                                            ColumnLayout {
                                                id: partialTextColumn
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.top: parent.top
                                                anchors.margins: 20
                                                spacing: 8

                                                Label {
                                                    text: qsTr("Live transcript")
                                                    color: win.muted
                                                    font.pixelSize: 12
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: backend.partialText
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 15
                                                }
                                            }
                                        }
                                        Rectangle {
                                            visible: backend.lastText !== "" || backend.outputWarning !== ""
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            implicitHeight: lastDictationColumn.implicitHeight + 40
                                            color: theme.colors.surface1 || theme.background
                                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                            radius: Math.min(12, theme.radius)

                                            ColumnLayout {
                                                id: lastDictationColumn
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.top: parent.top
                                                anchors.margins: 20
                                                spacing: 8

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    Label {
                                                        text: qsTr("Last dictation")
                                                        color: win.muted
                                                        font.pixelSize: 12
                                                    }
                                                    Item { Layout.fillWidth: true }
                                                    Button {
                                                        text: qsTr("Retry")
                                                        flat: true
                                                        visible: backend.lastTakeRetryable && backend.lastTakeId !== ""
                                                        enabled: backend.signedIn && !backend.retrying
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.retryHistory(backend.lastTakeId)
                                                    }
                                                    Button {
                                                        text: qsTr("Copy")
                                                        flat: true
                                                        enabled: backend.lastText !== ""
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.copyLast()
                                                    }
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: backend.lastText
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 16
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    visible: backend.outputWarning !== ""
                                                    text: backend.outputWarning
                                                    color: win.danger
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 13
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // History
                Item {
                    ColumnLayout {
                        x: Math.max(32, (parent.width - width) / 2)
                        y: 32
                        width: Math.min(960, Math.max(0, parent.width - 64))
                        height: Math.max(0, parent.height - 64)
                        spacing: 16

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("History")
                                font.pixelSize: 32
                                font.family: theme.displayFont
                            }
                            Item { Layout.fillWidth: true }
                            Button {
                                text: qsTr("Refresh")
                                flat: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.refreshHistory()
                            }
                            Button {
                                text: qsTr("Retry all")
                                flat: true
                                visible: backend.signedIn && backend.history.some(function(item) {
                                    return item.canRetry === true;
                                })
                                enabled: !backend.retrying
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.retryAllFailed()
                            }
                            Label {
                                visible: backend.retrying
                                text: qsTr("Retrying…")
                                color: win.muted
                                font.pixelSize: 12
                            }
                            Button {
                                text: qsTr("Clear history")
                                flat: true
                                enabled: backend.history.length > 0
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: {
                                    confirmDialog.clearAll = true;
                                    confirmDialog.open();
                                }
                            }
                        }

                        TextField {
                            id: historySearchField
                            objectName: "historySearchField"
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            placeholderText: qsTr("Search history")
                            Accessible.name: qsTr("Search history")
                            Material.roundedScale: theme.radius
                            onTextEdited: backend.searchHistory(text)
                            onAccepted: backend.searchHistory(text)
                        }

                        Item {
                            visible: backend.history.length === 0
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ColumnLayout {
                                anchors.centerIn: parent
                                spacing: 10
                                Image {
                                    Layout.alignment: Qt.AlignHCenter
                                    source: "qrc:/brand/kivi-bird.png"
                                    sourceSize.width: 76
                                    sourceSize.height: 72
                                    fillMode: Image.PreserveAspectFit
                                }
                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: historySearchField.text.length > 0
                                          ? qsTr("No matching dictations")
                                          : qsTr("No dictations yet")
                                    color: win.muted
                                    font.pixelSize: 15
                                }
                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.maximumWidth: 360
                                    horizontalAlignment: Text.AlignHCenter
                                    text: historySearchField.text.length > 0
                                          ? qsTr("No dictations match that search. Try another term or clear the search.")
                                          : qsTr("Finished dictations appear here. Press Space to record your first one.")
                                    color: win.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                }
                            }
                        }

                        ListView {
                            id: historyList
                            objectName: "historyList"
                            visible: backend.history.length > 0
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 8
                            model: backend.history

                            delegate: Rectangle {
                                required property var modelData
                                width: ListView.view.width
                                height: historyContent.implicitHeight + 32
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.selection
                                radius: Math.min(4, theme.radius)

                                ColumnLayout {
                                    id: historyContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 14
                                    anchors.topMargin: 12
                                    spacing: 6

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.status === "failed"
                                              ? qsTr("Failed: %1").arg(modelData.error)
                                              : (modelData.status === "rawOnly" || modelData.status === "suspect"
                                                 || modelData.status === "audioPending")
                                                ? (modelData.raw_text !== "" ? modelData.raw_text : qsTr("Couldn't safely finish this take"))
                                                : modelData.formatted_text
                                        color: (modelData.status === "failed" || modelData.status === "rawOnly"
                                                || modelData.status === "suspect" || modelData.status === "audioPending")
                                               ? win.danger : theme.foreground
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 4
                                        elide: Text.ElideRight
                                        font.pixelSize: 15
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10

                                        Label {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            text: modelData.app_name !== "" ? modelData.app_name : qsTr("Unknown app")
                                            color: win.muted
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            text: win.formatWhen(modelData.created_at)
                                            color: win.muted
                                            font.pixelSize: 11
                                        }
                                        Button {
                                            text: qsTr("Retry")
                                            flat: true
                                            visible: backend.signedIn && modelData.canRetry === true
                                            enabled: !backend.retrying
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.retryHistory(modelData.id)
                                        }
                                        Button {
                                            text: qsTr("Copy")
                                            flat: true
                                            enabled: modelData.formatted_text !== "" || modelData.raw_text !== ""
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.copyText(modelData.formatted_text !== "" ? modelData.formatted_text : modelData.raw_text)
                                        }
                                        Button {
                                            text: qsTr("Delete")
                                            flat: true
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: {
                                                win.pendingDeleteId = modelData.id;
                                                confirmDialog.clearAll = false;
                                                confirmDialog.open();
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Settings
                Item {
                    Flickable {
                        id: settingsFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: settingsColumn.implicitHeight + 64
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: settingsColumn
                            readonly property int sideMargin: 32
                            x: Math.max(sideMargin, (settingsFlick.width - width) / 2)
                            y: sideMargin
                            width: Math.min(960, Math.max(0, settingsFlick.width - 2 * sideMargin))
                            spacing: 24

                            Label {
                                text: qsTr("Settings")
                                font.pixelSize: 32
                                font.family: theme.displayFont
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("General")
                                    color: win.muted
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: generalContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: generalContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        GridLayout {
                                            id: languageRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Language")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Leave the language empty to let Kivi detect it")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            ComboBox {
                                                objectName: "languageBox"
                                                Accessible.name: qsTr("Language")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: languageRow.columns === 1
                                                model: win.languageOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                currentIndex: win.indexOfValue(win.languageOptions, backend.languageHint)
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setLanguageHint(win.languageOptions[currentIndex].value)
                                            }
                                        }

                                        GridLayout {
                                            id: styleRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Style")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Per-app styles from your account still apply unless you choose one here")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            ComboBox {
                                                objectName: "styleBox"
                                                Accessible.name: qsTr("Style")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: styleRow.columns === 1
                                                model: win.styleOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                currentIndex: win.indexOfValue(win.styleOptions, backend.stylePreset)
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setStylePreset(win.styleOptions[currentIndex].value)
                                            }
                                        }

                                        GridLayout {
                                            id: appearanceRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Appearance")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Follow the system theme or choose Kivi's light or dark appearance")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            ComboBox {
                                                objectName: "appearanceBox"
                                                Accessible.name: qsTr("Appearance")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: appearanceRow.columns === 1
                                                model: win.appearanceOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                currentIndex: win.indexOfValue(win.appearanceOptions, backend.appearance)
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setAppearance(win.appearanceOptions[currentIndex].value)
                                            }
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("Dictation")
                                    color: win.muted
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: dictationContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: dictationContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        GridLayout {
                                            id: autoPasteRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Auto-paste")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("When off, Kivi copies the text to the clipboard")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: autoPasteRow.columns === 1
                                                implicitHeight: autoPasteSwitch.implicitHeight
                                                Switch {
                                                    id: autoPasteSwitch
                                                    objectName: "autoPasteSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Auto-paste")
                                                    checked: backend.autoPaste
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setAutoPaste(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: voiceSendRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Voice send")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Say the trigger word at the end of a dictation to paste the text without the trigger. Requires auto-paste.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: voiceSendRow.columns === 1
                                                implicitHeight: voiceSendSwitch.implicitHeight
                                                Switch {
                                                    id: voiceSendSwitch
                                                    objectName: "voiceSendSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Voice send")
                                                    checked: backend.voiceSendEnabled
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setVoiceSendEnabled(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: voiceSendTriggerRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Trigger word")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Word or short phrase that ends a dictation")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: voiceSendTriggerRow.columns === 1
                                                implicitHeight: voiceSendTriggerField.implicitHeight
                                                TextField {
                                                    id: voiceSendTriggerField
                                                    objectName: "voiceSendTriggerField"
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    Accessible.name: qsTr("Trigger word")
                                                    text: backend.voiceSendTrigger
                                                    maximumLength: 64
                                                    placeholderText: qsTr("send")
                                                    Material.roundedScale: theme.radius
                                                    onEditingFinished: {
                                                        backend.setVoiceSendTrigger(text);
                                                        text = backend.voiceSendTrigger;
                                                    }
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: voiceSendAutoStopRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Stop on trigger")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("End recording as soon as the trigger is heard")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: voiceSendAutoStopRow.columns === 1
                                                implicitHeight: voiceSendAutoStopSwitch.implicitHeight
                                                Switch {
                                                    id: voiceSendAutoStopSwitch
                                                    objectName: "voiceSendAutoStopSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Stop on trigger")
                                                    checked: backend.voiceSendAutoStop
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setVoiceSendAutoStop(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: voiceSendPressEnterRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Press Enter")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Press Enter in the target after the trigger is handled")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: voiceSendPressEnterRow.columns === 1
                                                implicitHeight: voiceSendPressEnterSwitch.implicitHeight
                                                Switch {
                                                    id: voiceSendPressEnterSwitch
                                                    objectName: "voiceSendPressEnterSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Press Enter")
                                                    checked: backend.voiceSendPressEnter
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setVoiceSendPressEnter(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: voiceSendAllowTerminalsRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Enter in terminals")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Allow Enter in terminal windows. A terminal can run commands when it receives Enter.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: voiceSendAllowTerminalsRow.columns === 1
                                                implicitHeight: voiceSendAllowTerminalsSwitch.implicitHeight
                                                Switch {
                                                    id: voiceSendAllowTerminalsSwitch
                                                    objectName: "voiceSendAllowTerminalsSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Enter in terminals")
                                                    checked: backend.voiceSendAllowTerminals
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setVoiceSendAllowTerminals(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: voiceSendAllowUnverifiedFocusRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Allow unverified focus")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Paste and press Enter when Kivi can't verify the focused field")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: voiceSendAllowUnverifiedFocusRow.columns === 1
                                                implicitHeight: voiceSendAllowUnverifiedFocusSwitch.implicitHeight
                                                Switch {
                                                    id: voiceSendAllowUnverifiedFocusSwitch
                                                    objectName: "voiceSendAllowUnverifiedFocusSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Allow unverified focus")
                                                    checked: backend.voiceSendAllowUnverifiedFocus
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setVoiceSendAllowUnverifiedFocus(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: screenContextRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Screen context")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Read nearby on-screen text to spell names and terms. Incognito blocks this.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: screenContextRow.columns === 1
                                                implicitHeight: screenContextSwitch.implicitHeight
                                                Switch {
                                                    id: screenContextSwitch
                                                    objectName: "screenContextSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Screen context")
                                                    checked: backend.screenContext
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setScreenContext(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: incognitoRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Incognito")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Kivi doesn't save what you say. It still pastes each dictation. Incognito turns off when Kivi restarts.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: incognitoRow.columns === 1
                                                implicitHeight: incognitoSwitch.implicitHeight
                                                Switch {
                                                    id: incognitoSwitch
                                                    objectName: "incognitoSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Incognito")
                                                    checked: backend.incognito
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setIncognito(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: idleTimeoutRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Idle timeout")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Stop listening after this much silence")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: idleTimeoutRow.columns === 1
                                                implicitHeight: idleTimeoutSpin.implicitHeight
                                                SpinBox {
                                                    id: idleTimeoutSpin
                                                    objectName: "idleTimeoutSpin"
                                                    width: Math.min(parent.width, 180)
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Idle timeout in seconds")
                                                    from: 30
                                                    to: 1800
                                                    stepSize: 30
                                                    editable: true
                                                    value: backend.idleTimeoutSecs
                                                    textFromValue: function(value) { return value + " s"; }
                                                    valueFromText: function(text) {
                                                        const parsed = parseInt(text, 10);
                                                        return isNaN(parsed) ? backend.idleTimeoutSecs : parsed;
                                                    }
                                                    Material.roundedScale: theme.radius
                                                    onValueModified: backend.setIdleTimeoutSecs(value)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: microphoneRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Microphone")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Leave empty for the system default microphone")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: microphoneRow.columns === 1
                                                implicitHeight: microphoneControl.implicitHeight
                                                RowLayout {
                                                    id: microphoneControl
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    spacing: 8
                                                    ComboBox {
                                                        id: microphoneBox
                                                        objectName: "microphoneBox"
                                                        Accessible.name: qsTr("Microphone")
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 120
                                                        model: backend.audioDevices
                                                        textRole: "label"
                                                        valueRole: "name"
                                                        currentIndex: win.audioDeviceIndex(backend.inputDevice)
                                                        Material.roundedScale: theme.radius
                                                        onActivated: backend.setInputDevice(model[currentIndex].name)
                                                    }
                                                    Button {
                                                        objectName: "refreshMicrophonesButton"
                                                        text: qsTr("Refresh")
                                                        flat: true
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.refreshAudioDevices()
                                                    }
                                                }
                                            }
                                        }
                                        Label {
                                            objectName: "microphoneListError"
                                            visible: backend.audioDevicesFailed
                                            Layout.fillWidth: true
                                            text: qsTr("Could not read the microphone list.")
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("Pill & sounds")
                                    color: win.muted
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: pillContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: pillContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        GridLayout {
                                            id: pillVisibilityRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Show pill")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Show the pill all the time, only while talking, or never")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            ComboBox {
                                                id: pillVisibilityBox
                                                objectName: "pillVisibilityBox"
                                                Accessible.name: qsTr("Show pill")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: pillVisibilityRow.columns === 1
                                                model: win.pillVisibilityOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                currentIndex: win.indexOfValue(win.pillVisibilityOptions, backend.pillVisibility)
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setPillVisibility(win.pillVisibilityOptions[currentIndex].value)
                                            }
                                        }

                                        GridLayout {
                                            id: pillPositionRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Position")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Pin the pill to the top or bottom center of the active screen")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            ComboBox {
                                                id: pillPositionBox
                                                objectName: "pillPositionBox"
                                                Accessible.name: qsTr("Position")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: pillPositionRow.columns === 1
                                                model: win.pillPositionOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                currentIndex: win.indexOfValue(win.pillPositionOptions, backend.pillPosition)
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setPillPosition(win.pillPositionOptions[currentIndex].value)
                                            }
                                        }

                                        GridLayout {
                                            id: pillSizeRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Pill size")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("%1% of the app's pill").arg(Math.round(backend.pillScale * 100))
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Slider {
                                                id: pillSizeSlider
                                                objectName: "pillSizeSlider"
                                                Accessible.name: qsTr("Pill size")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: pillSizeRow.columns === 1
                                                from: 0.8
                                                to: 1.6
                                                stepSize: 0.05
                                                value: backend.pillScale
                                                onMoved: backend.setPillScale(value)
                                            }
                                        }

                                        GridLayout {
                                            id: soundsRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Sounds")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Tones when recording starts, stops, or finishes")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: soundsRow.columns === 1
                                                implicitHeight: soundsSwitch.implicitHeight
                                                Switch {
                                                    id: soundsSwitch
                                                    objectName: "soundsSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Sounds")
                                                    checked: backend.sounds
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setSounds(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: audioWhenDictatingRow
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Audio when dictating")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("What happens to music and video while Kivi listens")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            ComboBox {
                                                id: audioWhenDictatingBox
                                                objectName: "audioWhenDictatingBox"
                                                Accessible.name: qsTr("Audio when dictating")
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: audioWhenDictatingRow.columns === 1
                                                model: win.audioWhenDictatingOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                currentIndex: win.indexOfValue(win.audioWhenDictatingOptions,
                                                                               backend.audioWhenDictating)
                                                Material.roundedScale: theme.radius
                                                onActivated: backend.setAudioWhenDictating(
                                                                 win.audioWhenDictatingOptions[currentIndex].value)
                                            }
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                id: privacySection
                                objectName: "privacySection"
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("Privacy & data")
                                    color: win.muted
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: privacyContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: privacyContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        GridLayout {
                                            id: clipboardHistoryRow
                                            objectName: "clipboardHistoryRow"
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Clipboard history")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Keep a searchable history of your dictations and copies on this computer. Incognito pauses it.")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: clipboardHistoryRow.columns === 1
                                                implicitHeight: clipboardHistorySwitch.implicitHeight
                                                Switch {
                                                    id: clipboardHistorySwitch
                                                    objectName: "clipboardHistorySwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Clipboard history")
                                                    checked: backend.clipboardHistory
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setClipboardHistory(checked)
                                                }
                                            }
                                        }

                                        GridLayout {
                                            id: retryFailedRow
                                            objectName: "retryFailedRow"
                                            Layout.fillWidth: true
                                            columns: width >= 560 ? 2 : 1
                                            columnSpacing: 24
                                            rowSpacing: 8

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: qsTr("Retry failed dictations")
                                                    font.pixelSize: 14
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Keep failed recordings on this PC so you can retry them")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Item {
                                                Layout.preferredWidth: 320
                                                Layout.fillWidth: retryFailedRow.columns === 1
                                                implicitHeight: retainFailedTakeAudioSwitch.implicitHeight
                                                Switch {
                                                    id: retainFailedTakeAudioSwitch
                                                    objectName: "retainFailedTakeAudioSwitch"
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    Accessible.name: qsTr("Retry failed dictations")
                                                    checked: backend.retainFailedTakeAudio
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setRetainFailedTakeAudio(checked)
                                                }
                                            }
                                        }

                                        Rectangle {
                                            id: privacyLocalWarningRow
                                            objectName: "privacyLocalWarningRow"
                                            visible: backend.privacyLocalWarning !== ""
                                            Layout.fillWidth: true
                                            implicitHeight: privacyLocalWarningLabel.implicitHeight + 20
                                            color: "transparent"
                                            border.color: win.danger
                                            radius: Math.min(8, theme.radius)

                                            Label {
                                                id: privacyLocalWarningLabel
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                anchors.margins: 10
                                                text: backend.privacyLocalWarning
                                                color: win.danger
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 13
                                            }
                                        }

                                        Label {
                                            visible: !backend.signedIn
                                            Layout.fillWidth: true
                                            text: qsTr("Sign in to manage privacy and data.")
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }

                                        ColumnLayout {
                                            visible: backend.signedIn
                                            Layout.fillWidth: true
                                            spacing: 12

                                            Rectangle {
                                                id: privacyErrorRow
                                                visible: backend.privacyError !== ""
                                                Layout.fillWidth: true
                                                implicitHeight: privacyErrorContent.implicitHeight + 20
                                                color: "transparent"
                                                border.color: win.danger
                                                radius: Math.min(8, theme.radius)

                                                RowLayout {
                                                    id: privacyErrorContent
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.top: parent.top
                                                    anchors.margins: 10
                                                    spacing: 8
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: backend.privacyError
                                                        color: win.danger
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 13
                                                    }
                                                    Button {
                                                        text: qsTr("Retry")
                                                        flat: true
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.refreshPrivacy()
                                                    }
                                                }
                                            }

                                            Label {
                                                visible: backend.privacyLoading && !backend.privacyLoaded
                                                Layout.fillWidth: true
                                                text: qsTr("Loading privacy settings…")
                                                color: win.muted
                                                font.pixelSize: 13
                                            }

                                            Rectangle {
                                                id: privacyZdrBanner
                                                objectName: "privacyZdrBanner"
                                                visible: backend.privacyLoaded && backend.zdrActive
                                                Layout.fillWidth: true
                                                implicitHeight: zdrBannerLabel.implicitHeight + 24
                                                color: theme.colors.accentWash || theme.colors.surface2 || theme.background
                                                border.color: theme.accent
                                                radius: Math.min(10, theme.radius)

                                                Label {
                                                    id: zdrBannerLabel
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    anchors.margins: 12
                                                    text: qsTr("Zero data retention is on. New history and memory stay on this device. Audio is still sent for transcription.")
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 13
                                                }
                                            }

                                            GridLayout {
                                                id: deviceOnlyRow
                                                Layout.fillWidth: true
                                                columns: width >= 560 ? 2 : 1
                                                columnSpacing: 24
                                                rowSpacing: 8

                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: qsTr("Keep my memory on this device only")
                                                        font.pixelSize: 14
                                                        wrapMode: Text.Wrap
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: backend.privacyLoaded
                                                              ? qsTr("New history and learned memory stay on this PC. Audio still goes to Kivi for transcription. When retention is on, Kivi briefly reads the field where you dictated, including existing text, to learn your corrections. This differs from Read nearby text.")
                                                              : backend.privacyError !== ""
                                                                ? qsTr("Server retention couldn't be verified. Reopen this page before relying on this setting.")
                                                                : qsTr("Loading privacy settings…")
                                                        color: win.muted
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 12
                                                    }
                                                }
                                                Item {
                                                    Layout.preferredWidth: 320
                                                    Layout.fillWidth: deviceOnlyRow.columns === 1
                                                    implicitHeight: deviceOnlySwitch.implicitHeight
                                                    Switch {
                                                        id: deviceOnlySwitch
                                                        objectName: "deviceOnlySwitch"
                                                        anchors.left: parent.left
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        Accessible.name: qsTr("Keep my memory on this device only")
                                                        checked: !backend.dataRetentionEnabled || backend.orgEnforceZdr
                                                        enabled: backend.privacyLoaded && !backend.privacyLoading && !backend.orgEnforceZdr
                                                        Material.roundedScale: theme.radius
                                                        onToggled: backend.setDataRetention(!checked)
                                                    }
                                                }
                                            }

                                            GridLayout {
                                                id: deletionRow
                                                Layout.fillWidth: true
                                                columns: width >= 560 ? 2 : 1
                                                columnSpacing: 24
                                                rowSpacing: 8

                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: backend.pendingDeletionId !== ""
                                                              ? qsTr("Deletion scheduled")
                                                              : qsTr("Delete my dictation data…")
                                                        font.pixelSize: 14
                                                        wrapMode: Text.Wrap
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: backend.pendingDeletionId !== ""
                                                              ? qsTr("Kivi will wipe your dictation data on %1. You can cancel until then.")
                                                                    .arg(win.formatDay(backend.pendingDeletionPurgeAt))
                                                              : qsTr("Kivi wipes your dictation data from Sarvam's servers in 7 days. Deletion removes history from this computer when it completes.")
                                                        color: win.muted
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 12
                                                    }
                                                }
                                                Item {
                                                    Layout.preferredWidth: 320
                                                    Layout.fillWidth: deletionRow.columns === 1
                                                    implicitHeight: Math.max(scheduleDeletionButton.implicitHeight,
                                                                             cancelDeletionButton.implicitHeight)
                                                    Button {
                                                        id: cancelDeletionButton
                                                        objectName: "cancelDeletionButton"
                                                        visible: backend.pendingDeletionId !== ""
                                                        anchors.left: parent.left
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        flat: true
                                                        text: qsTr("Cancel deletion")
                                                        enabled: backend.privacyLoaded && !backend.privacyLoading
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: backend.cancelDeletion()
                                                    }
                                                    Button {
                                                        id: scheduleDeletionButton
                                                        objectName: "scheduleDeletionButton"
                                                        visible: backend.pendingDeletionId === ""
                                                        anchors.left: parent.left
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        flat: true
                                                        text: qsTr("Schedule deletion…")
                                                        enabled: backend.privacyLoaded && !backend.privacyLoading
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: {
                                                            confirmDialog.clearAll = false;
                                                            confirmDialog.shortcutDelete = false;
                                                            confirmDialog.dictionaryDelete = false;
                                                            confirmDialog.memoryForget = false;
                                                            confirmDialog.privacyDelete = true;
                                                            confirmDialog.open();
                                                        }
                                                    }
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Organization policy")
                                                color: win.muted
                                                font.pixelSize: 12
                                            }

                                            GridLayout {
                                                id: orgTrainingRow
                                                Layout.fillWidth: true
                                                columns: width >= 560 ? 2 : 1
                                                columnSpacing: 24
                                                rowSpacing: 8

                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: qsTr("Don't use dictation data to train AI models")
                                                        font.pixelSize: 14
                                                        wrapMode: Text.Wrap
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: win.orgPolicyCaption(backend.orgCanEdit, false)
                                                        color: win.muted
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 12
                                                    }
                                                }
                                                Item {
                                                    Layout.preferredWidth: 320
                                                    Layout.fillWidth: orgTrainingRow.columns === 1
                                                    implicitHeight: orgTrainingSwitch.implicitHeight
                                                    Switch {
                                                        id: orgTrainingSwitch
                                                        objectName: "orgTrainingSwitch"
                                                        anchors.left: parent.left
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        Accessible.name: qsTr("Don't use dictation data to train AI models")
                                                        checked: backend.orgTrainingOptOut || backend.orgEnforceZdr
                                                        enabled: backend.privacyLoaded && !backend.privacyLoading && backend.orgRoleKnown
                                                                 && backend.orgPolicyKnown && backend.orgCanEdit && !backend.orgEnforceZdr
                                                        Material.roundedScale: theme.radius
                                                        onToggled: backend.setOrgTrainingOptOut(checked)
                                                    }
                                                }
                                            }

                                            GridLayout {
                                                id: orgZdrRow
                                                Layout.fillWidth: true
                                                columns: width >= 560 ? 2 : 1
                                                columnSpacing: 24
                                                rowSpacing: 8

                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: qsTr("Apply zero data retention")
                                                        font.pixelSize: 14
                                                        wrapMode: Text.Wrap
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: win.orgPolicyCaption(backend.orgCanEdit, true)
                                                        color: win.muted
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 12
                                                    }
                                                }
                                                Item {
                                                    Layout.preferredWidth: 320
                                                    Layout.fillWidth: orgZdrRow.columns === 1
                                                    implicitHeight: orgZdrSwitch.implicitHeight
                                                    Switch {
                                                        id: orgZdrSwitch
                                                        objectName: "orgZdrSwitch"
                                                        anchors.left: parent.left
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        Accessible.name: qsTr("Apply zero data retention")
                                                        checked: backend.orgEnforceZdr
                                                        enabled: backend.privacyLoaded && !backend.privacyLoading && backend.orgRoleKnown
                                                                 && backend.orgPolicyKnown && backend.orgCanEdit
                                                        Material.roundedScale: theme.radius
                                                        onToggled: backend.setOrgEnforceZdr(checked)
                                                    }
                                                }
                                            }

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Button {
                                                    objectName: "privacyPolicyButton"
                                                    text: qsTr("Privacy policy")
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: Qt.openUrlExternally("https://heykivi.ai/privacy")
                                                }
                                                Item { Layout.fillWidth: true }
                                            }
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                id: planSection
                                objectName: "planSection"
                                Layout.fillWidth: true
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        text: qsTr("Plan & billing")
                                        color: win.muted
                                        font.pixelSize: 13
                                    }
                                    Item { Layout.fillWidth: true }
                                    Button {
                                        objectName: "planRefreshButton"
                                        text: qsTr("Refresh")
                                        flat: true
                                        enabled: backend.signedIn && win.planUsage.loading !== true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.refreshUsage()
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: planContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: planContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        Label {
                                            visible: !backend.signedIn
                                            Layout.fillWidth: true
                                            text: qsTr("Sign in to see your plan and usage")
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }
                                        Label {
                                            visible: backend.signedIn && win.planUsage.loaded !== true
                                                     && win.planUsage.loading === true
                                            Layout.fillWidth: true
                                            text: qsTr("Loading usage…")
                                            color: win.muted
                                            font.pixelSize: 13
                                        }
                                        Label {
                                            visible: backend.signedIn && win.planUsage.loaded !== true
                                                     && win.planUsage.loading !== true
                                            Layout.fillWidth: true
                                            text: (win.planUsage.error || "") !== ""
                                                  ? win.planUsage.error : qsTr("Usage unavailable")
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }

                                        ColumnLayout {
                                            visible: backend.signedIn && win.planUsage.loaded === true
                                            Layout.fillWidth: true
                                            spacing: 10

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    text: qsTr("Kivi")
                                                    font.pixelSize: 22
                                                    font.family: theme.displayFont
                                                }
                                                Label {
                                                    text: win.planUsage.plan || qsTr("Plan unavailable")
                                                    color: theme.colors.accentText || theme.accent
                                                    font.pixelSize: 22
                                                    font.family: theme.displayFont
                                                }
                                                Item { Layout.fillWidth: true }
                                                Label {
                                                    visible: (win.planUsage.remainingText || "") !== ""
                                                    text: win.planUsage.remainingText || ""
                                                    color: win.muted
                                                    font.pixelSize: 12
                                                }
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: win.planUsage.usageText || ""
                                                color: theme.foreground
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 16
                                            }
                                            Rectangle {
                                                objectName: "planUsageBar"
                                                visible: win.planUsage.hasLimit === true
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 6
                                                radius: 3
                                                color: theme.colors.border1 || theme.colors.selection
                                                Rectangle {
                                                    width: parent.width * Math.max(0, Math.min(1, Number(win.planUsage.fraction || 0)))
                                                    height: parent.height
                                                    radius: 3
                                                    color: win.planUsage.high === true
                                                           ? win.danger
                                                           : (theme.colors.accentText || theme.accent)
                                                }
                                            }
                                            Label {
                                                visible: (win.planUsage.resetLine || "") !== ""
                                                Layout.fillWidth: true
                                                text: win.planUsage.resetLine || ""
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Label {
                                                visible: win.planUsage.limitReached === true
                                                         && (win.planUsage.limitText || "") !== ""
                                                Layout.fillWidth: true
                                                text: win.planUsage.limitText || ""
                                                color: win.danger
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 1
                                                color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 32
                                                ColumnLayout {
                                                    spacing: 2
                                                    Label {
                                                        text: qsTr("Words")
                                                        color: win.muted
                                                        font.pixelSize: 11
                                                    }
                                                    Label {
                                                        text: win.planUsage.wordsBenefit || qsTr("Unavailable")
                                                        color: theme.foreground
                                                        font.pixelSize: 13
                                                    }
                                                }
                                                ColumnLayout {
                                                    spacing: 2
                                                    Label {
                                                        text: qsTr("Dictations")
                                                        color: win.muted
                                                        font.pixelSize: 11
                                                    }
                                                    Label {
                                                        text: qsTr("Up to 1 hour each")
                                                        color: theme.foreground
                                                        font.pixelSize: 13
                                                    }
                                                }
                                                Item { Layout.fillWidth: true }
                                            }
                                            Label {
                                                visible: win.planUsage.licenceActive === true
                                                Layout.fillWidth: true
                                                text: win.planUsage.licenceText || ""
                                                color: theme.colors.accentText || theme.accent
                                                font.pixelSize: 13
                                            }
                                            Label {
                                                visible: (win.planUsage.licenceNote || "") !== ""
                                                Layout.fillWidth: true
                                                text: win.planUsage.licenceNote || ""
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                id: accountSection
                                objectName: "accountSection"
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("Account")
                                    color: win.muted
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: accountRow.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    RowLayout {
                                        id: accountRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: backend.signedIn
                                                          ? (backend.name !== "" ? backend.name : backend.email)
                                                          : qsTr("Not signed in")
                                                    font.pixelSize: 15
                                                    elide: Text.ElideRight
                                                }
                                                Label {
                                                    objectName: "accountPlanBadge"
                                                    visible: backend.signedIn
                                                             && (win.planUsage.plan || "") !== ""
                                                             && (win.planUsage.plan || "").toLowerCase() !== "free"
                                                    text: win.planUsage.plan || ""
                                                    color: theme.colors.accentText || theme.accent
                                                    font.pixelSize: 11
                                                    font.bold: true
                                                }
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                visible: backend.signedIn && backend.email !== ""
                                                text: backend.email
                                                color: win.muted
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                visible: backend.signedIn
                                                text: qsTr("Personal workspace")
                                                color: win.muted
                                                font.pixelSize: 11
                                            }
                                        }
                                        Button {
                                            text: qsTr("Sign out")
                                            flat: true
                                            enabled: backend.signedIn
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.signOut()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Shortcuts
                Item {
                    id: shortcutsPage
                    objectName: "shortcutsPage"
                    property string editingId: ""
                    property bool pendingSave: false
                    property string formError: ""

                    function resetForm() {
                        editingId = "";
                        shortcutTriggerField.text = "";
                        shortcutReplacementField.text = "";
                        shortcutDescriptionField.text = "";
                        formError = "";
                    }

                    function beginEdit(shortcut) {
                        editingId = shortcut.id || "";
                        shortcutTriggerField.text = shortcut.trigger || "";
                        shortcutReplacementField.text = shortcut.replacement || "";
                        shortcutDescriptionField.text = shortcut.description || "";
                        formError = "";
                        shortcutsFlick.contentY = 0;
                        shortcutTriggerField.forceActiveFocus();
                    }

                    function submitForm() {
                        const trigger = shortcutTriggerField.text.trim();
                        const replacement = shortcutReplacementField.text;
                        const description = shortcutDescriptionField.text.trim();
                        if (trigger.length === 0) {
                            formError = qsTr("Say what you'd speak. The trigger can't be empty.");
                            shortcutTriggerField.forceActiveFocus();
                            return;
                        }
                        if (replacement.trim().length === 0) {
                            formError = qsTr("add the text the trigger should expand to");
                            shortcutReplacementField.forceActiveFocus();
                            return;
                        }
                        if (editingId === "" && backend.shortcutsActiveLimit > 0
                                && backend.shortcutsActiveCount >= backend.shortcutsActiveLimit) {
                            formError = qsTr("You've reached the limit of %1 active shortcuts. Delete one to add another.")
                                    .arg(backend.shortcutsActiveLimit);
                            return;
                        }
                        formError = "";
                        pendingSave = true;
                        if (editingId !== "")
                            backend.updateShortcut(editingId, trigger, replacement, description);
                        else
                            backend.createShortcut(trigger, replacement, description);
                    }

                    Connections {
                        target: backend
                        function onShortcutsChanged() {
                            if (shortcutsPage.pendingSave && !backend.shortcutsLoading) {
                                shortcutsPage.pendingSave = false;
                                if (backend.shortcutsError === "")
                                    shortcutsPage.resetForm();
                            }
                        }
                    }

                    Flickable {
                        id: shortcutsFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: shortcutsColumn.implicitHeight + 64
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: shortcutsColumn
                            readonly property int sideMargin: 32
                            x: Math.max(sideMargin, (shortcutsFlick.width - width) / 2)
                            y: sideMargin
                            width: Math.min(960, Math.max(0, shortcutsFlick.width - 2 * sideMargin))
                            spacing: 20

                            Label {
                                text: qsTr("Spoken shortcuts")
                                font.pixelSize: 32
                                font.family: theme.displayFont
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Say a trigger and Kivi types the replacement.")
                                color: win.muted
                                wrapMode: Text.Wrap
                            }

                            Rectangle {
                                visible: !backend.signedIn
                                Layout.fillWidth: true
                                implicitHeight: signedOutShortcuts.implicitHeight + 48
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: signedOutShortcuts
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 8

                                    Image {
                                        Layout.alignment: Qt.AlignHCenter
                                        source: "qrc:/brand/kivi-bird.png"
                                        sourceSize.width: 64
                                        sourceSize.height: 60
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Sign in to manage spoken shortcuts.")
                                        font.pixelSize: 16
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Your shortcuts stay on your Sarvam account.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                            }

                            ColumnLayout {
                                visible: backend.signedIn
                                Layout.fillWidth: true
                                spacing: 20

                                Rectangle {
                                    visible: backend.shortcutsError !== ""
                                    Layout.fillWidth: true
                                    implicitHeight: shortcutsErrorRow.implicitHeight + 20
                                    color: "transparent"
                                    border.color: win.danger
                                    radius: Math.min(8, theme.radius)

                                    RowLayout {
                                        id: shortcutsErrorRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 8

                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Shortcut request failed: %1").arg(backend.shortcutsError)
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }
                                        Button {
                                            text: qsTr("Reload")
                                            flat: true
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.refreshShortcuts()
                                        }
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: shortcutFormColumn.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: shortcutFormColumn
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        Label {
                                            text: shortcutsPage.editingId !== ""
                                                  ? qsTr("Edit shortcut")
                                                  : qsTr("Add a shortcut")
                                            font.pixelSize: 16
                                            font.family: theme.displayFont
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: qsTr("Trigger")
                                                font.pixelSize: 13
                                            }
                                            TextField {
                                                id: shortcutTriggerField
                                                objectName: "shortcutTriggerField"
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("What you say")
                                                maximumLength: 120
                                                enabled: !backend.shortcutsLoading
                                                Accessible.name: qsTr("Trigger")
                                                Material.roundedScale: theme.radius
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: qsTr("Replacement")
                                                font.pixelSize: 13
                                            }
                                            TextArea {
                                                id: shortcutReplacementField
                                                objectName: "shortcutReplacementField"
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 86
                                                placeholderText: qsTr("What Kivi types instead")
                                                wrapMode: TextEdit.Wrap
                                                enabled: !backend.shortcutsLoading
                                                Accessible.name: qsTr("Replacement")
                                                Material.roundedScale: theme.radius
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: qsTr("Description (optional)")
                                                font.pixelSize: 13
                                            }
                                            TextField {
                                                id: shortcutDescriptionField
                                                objectName: "shortcutDescriptionField"
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("Optional note")
                                                maximumLength: 1000
                                                enabled: !backend.shortcutsLoading
                                                Accessible.name: qsTr("Description (optional)")
                                                Material.roundedScale: theme.radius
                                                onAccepted: shortcutsPage.submitForm()
                                            }
                                        }
                                        Label {
                                            visible: shortcutsPage.formError !== ""
                                            Layout.fillWidth: true
                                            text: shortcutsPage.formError
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8

                                            Label {
                                                Layout.fillWidth: true
                                                visible: backend.shortcutsActiveLimit > 0
                                                text: qsTr("%1 of %2 shortcuts used")
                                                      .arg(backend.shortcutsActiveCount)
                                                      .arg(backend.shortcutsActiveLimit)
                                                color: win.muted
                                                font.pixelSize: 12
                                            }
                                            Button {
                                                visible: shortcutsPage.editingId !== ""
                                                text: qsTr("Cancel")
                                                flat: true
                                                focusPolicy: Qt.NoFocus
                                                Material.roundedScale: theme.radius
                                                onClicked: shortcutsPage.resetForm()
                                            }
                                            PrimaryButton {
                                                id: shortcutSubmitButton
                                                objectName: "shortcutSubmitButton"
                                                text: shortcutsPage.editingId !== ""
                                                      ? qsTr("Save changes")
                                                      : qsTr("Add shortcut")
                                                enabled: !backend.shortcutsLoading
                                                         && (shortcutsPage.editingId !== ""
                                                             || backend.shortcutsActiveLimit <= 0
                                                             || backend.shortcutsActiveCount < backend.shortcutsActiveLimit)
                                                onClicked: shortcutsPage.submitForm()
                                            }
                                        }
                                        Label {
                                            visible: shortcutsPage.editingId === ""
                                                     && backend.shortcutsActiveLimit > 0
                                                     && backend.shortcutsActiveCount >= backend.shortcutsActiveLimit
                                            Layout.fillWidth: true
                                            text: qsTr("You've reached the limit of %1 active shortcuts. Delete one to add another.")
                                                  .arg(backend.shortcutsActiveLimit)
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Your shortcuts")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                Label {
                                    visible: backend.shortcutsLoading && backend.shortcuts.length === 0
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Loading shortcuts…")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                ColumnLayout {
                                    visible: !backend.shortcutsLoading && backend.shortcuts.length === 0
                                             && backend.shortcutsError === ""
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("No spoken shortcuts yet")
                                        font.pixelSize: 15
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Add a trigger and the text it should expand to above.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Repeater {
                                    model: backend.shortcuts
                                    delegate: Rectangle {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: shortcutCardColumn.implicitHeight + 32
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                        radius: Math.min(12, theme.radius)

                                        ColumnLayout {
                                            id: shortcutCardColumn
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 16
                                            spacing: 8

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: modelData.trigger || ""
                                                    font.pixelSize: 15
                                                    wrapMode: Text.Wrap
                                                }
                                                Button {
                                                    text: qsTr("Edit")
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: shortcutsPage.beginEdit(modelData)
                                                }
                                                Button {
                                                    text: qsTr("Delete")
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: {
                                                        win.pendingShortcutId = modelData.id || "";
                                                        confirmDialog.clearAll = false;
                                                        confirmDialog.shortcutDelete = true;
                                                        confirmDialog.open();
                                                    }
                                                }
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.replacement || ""
                                                color: theme.foreground
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 4
                                                elide: Text.ElideRight
                                                font.pixelSize: 14
                                            }
                                            Label {
                                                visible: (modelData.description || "") !== ""
                                                Layout.fillWidth: true
                                                text: modelData.description || ""
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Label {
                                                visible: modelData.is_active === false
                                                text: qsTr("Inactive")
                                                color: win.muted
                                                font.pixelSize: 11
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Dictionary
                Item {
                    id: dictionaryPage
                    objectName: "dictionaryPage"
                    property string editingId: ""
                    property bool pendingSave: false
                    property bool pendingAlias: false
                    property string formError: ""
                    property var editingAliases: []

                    function wrongFormList(forms) {
                        const out = [];
                        for (let i = 0; i < forms.length; ++i) {
                            if (forms[i].heardForm)
                                out.push(forms[i].heardForm);
                        }
                        return out.join(", ");
                    }

                    function resetForm() {
                        editingId = "";
                        dictionaryWordField.text = "";
                        dictionaryNoteField.text = "";
                        dictionaryCategoryBox.currentIndex =
                                win.indexOfValue(win.dictionaryCategoryOptions, "other");
                        dictionaryAliasField.text = "";
                        editingAliases = [];
                        formError = "";
                    }

                    function beginEdit(item) {
                        editingId = item.id || "";
                        dictionaryWordField.text = item.canonicalWords || "";
                        dictionaryNoteField.text = item.description || "";
                        dictionaryCategoryBox.currentIndex =
                                win.indexOfValue(win.dictionaryCategoryOptions, item.category || "other");
                        editingAliases = (item.wrongForms || []).slice();
                        dictionaryAliasField.text = "";
                        formError = "";
                        dictionaryFlick.contentY = 0;
                        dictionaryWordField.forceActiveFocus();
                    }

                    function syncAliases() {
                        if (editingId === "")
                            return;
                        const terms = backend.dictionaryTerms;
                        for (let i = 0; i < terms.length; ++i) {
                            if (terms[i].id === editingId) {
                                editingAliases = (terms[i].wrongForms || []).slice();
                                return;
                            }
                        }
                    }

                    function submitForm() {
                        const word = dictionaryWordField.text.trim();
                        if (word.length === 0) {
                            formError = qsTr("Add a word or name first.");
                            dictionaryWordField.forceActiveFocus();
                            return;
                        }
                        formError = "";
                        pendingSave = true;
                        const note = dictionaryNoteField.text.trim();
                        const category = win.dictionaryCategoryOptions[dictionaryCategoryBox.currentIndex].value;
                        if (editingId !== "")
                            backend.updateDictionaryTerm(editingId, word, note, category);
                        else
                            backend.createDictionaryTerm(word, note, category, dictionaryAliasField.text.trim());
                    }

                    function addAlias() {
                        const form = dictionaryAliasField.text.trim();
                        if (form.length === 0) {
                            formError = qsTr("Add a wrong form first.");
                            dictionaryAliasField.forceActiveFocus();
                            return;
                        }
                        formError = "";
                        pendingAlias = true;
                        backend.addDictionaryAlias(editingId, form);
                    }

                    function removeAlias(aliasId) {
                        pendingAlias = true;
                        backend.removeDictionaryAlias(aliasId);
                    }

                    Connections {
                        target: backend
                        function onMemoryChanged() {
                            if (dictionaryPage.pendingAlias && !backend.memoryLoading) {
                                dictionaryPage.pendingAlias = false;
                                if (backend.memoryError === "") {
                                    dictionaryAliasField.text = "";
                                    dictionaryPage.syncAliases();
                                }
                            }
                            if (dictionaryPage.pendingSave && !backend.memoryLoading) {
                                dictionaryPage.pendingSave = false;
                                if (backend.memoryError === "")
                                    dictionaryPage.resetForm();
                            }
                        }
                    }

                    Flickable {
                        id: dictionaryFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: dictionaryColumn.implicitHeight + 64
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: dictionaryColumn
                            readonly property int sideMargin: 32
                            x: Math.max(sideMargin, (dictionaryFlick.width - width) / 2)
                            y: sideMargin
                            width: Math.min(960, Math.max(0, dictionaryFlick.width - 2 * sideMargin))
                            spacing: 20

                            Label {
                                text: qsTr("Dictionary")
                                font.pixelSize: 32
                                font.family: theme.displayFont
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Teach Kivi the names and words you use.")
                                color: win.muted
                                wrapMode: Text.Wrap
                            }

                            Rectangle {
                                visible: !backend.signedIn
                                Layout.fillWidth: true
                                implicitHeight: signedOutDictionary.implicitHeight + 48
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: signedOutDictionary
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 8
                                    Image {
                                        Layout.alignment: Qt.AlignHCenter
                                        source: "qrc:/brand/kivi-bird.png"
                                        sourceSize.width: 64
                                        sourceSize.height: 60
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Sign in to manage your dictionary.")
                                        font.pixelSize: 16
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Your dictionary syncs with your Sarvam account.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                            }

                            ColumnLayout {
                                visible: backend.signedIn
                                Layout.fillWidth: true
                                spacing: 20

                                Rectangle {
                                    visible: backend.memoryError !== ""
                                    Layout.fillWidth: true
                                    implicitHeight: dictionaryErrorRow.implicitHeight + 20
                                    color: "transparent"
                                    border.color: win.danger
                                    radius: Math.min(8, theme.radius)
                                    RowLayout {
                                        id: dictionaryErrorRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 8
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Memory request failed: %1").arg(backend.memoryError)
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }
                                        Button {
                                            text: qsTr("Reload")
                                            flat: true
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.refreshMemory()
                                        }
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: dictionaryFormColumn.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: dictionaryFormColumn
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 12

                                        Label {
                                            text: dictionaryPage.editingId !== ""
                                                  ? qsTr("Edit word")
                                                  : qsTr("Add a word")
                                            font.pixelSize: 16
                                            font.family: theme.displayFont
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: qsTr("Word or name")
                                                font.pixelSize: 13
                                            }
                                            TextField {
                                                id: dictionaryWordField
                                                objectName: "dictionaryWordField"
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("How Kivi should spell it")
                                                enabled: !backend.memoryLoading
                                                Accessible.name: qsTr("Word or name")
                                                Material.roundedScale: theme.radius
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: qsTr("Note (optional)")
                                                font.pixelSize: 13
                                            }
                                            TextField {
                                                id: dictionaryNoteField
                                                objectName: "dictionaryNoteField"
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("What it means or where it comes from")
                                                enabled: !backend.memoryLoading
                                                Accessible.name: qsTr("Note (optional)")
                                                Material.roundedScale: theme.radius
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            Label {
                                                text: qsTr("Category")
                                                font.pixelSize: 13
                                            }
                                            ComboBox {
                                                id: dictionaryCategoryBox
                                                objectName: "dictionaryCategoryBox"
                                                Layout.fillWidth: true
                                                Layout.maximumWidth: 420
                                                model: win.dictionaryCategoryOptions
                                                textRole: "label"
                                                valueRole: "value"
                                                enabled: !backend.memoryLoading
                                                Accessible.name: qsTr("Category")
                                                Material.roundedScale: theme.radius
                                            }
                                        }
                                        Label {
                                            visible: dictionaryPage.formError !== ""
                                            Layout.fillWidth: true
                                            text: dictionaryPage.formError
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 8

                                            Label {
                                                text: qsTr("Also heard as")
                                                font.pixelSize: 13
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Add the ways Kivi mishears this word so it learns the correct spelling.")
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Label {
                                                visible: dictionaryPage.editingId !== ""
                                                         && dictionaryPage.editingAliases.length === 0
                                                text: qsTr("No wrong forms taught yet.")
                                                color: win.muted
                                                font.pixelSize: 12
                                            }
                                            Repeater {
                                                model: dictionaryPage.editingAliases
                                                delegate: RowLayout {
                                                    required property var modelData
                                                    Layout.fillWidth: true
                                                    spacing: 8
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.heardForm || ""
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 13
                                                    }
                                                    Button {
                                                        text: qsTr("Remove")
                                                        flat: true
                                                        focusPolicy: Qt.NoFocus
                                                        Material.roundedScale: theme.radius
                                                        onClicked: dictionaryPage.removeAlias(modelData.id)
                                                    }
                                                }
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                TextField {
                                                    id: dictionaryAliasField
                                                    objectName: "dictionaryAliasField"
                                                    Layout.fillWidth: true
                                                    placeholderText: qsTr("A misheard form")
                                                    enabled: !backend.memoryLoading
                                                    Accessible.name: qsTr("A misheard form")
                                                    Material.roundedScale: theme.radius
                                                    onAccepted: dictionaryPage.editingId !== ""
                                                                ? dictionaryPage.addAlias()
                                                                : dictionaryPage.submitForm()
                                                }
                                                Button {
                                                    objectName: "dictionaryAddAliasButton"
                                                    visible: dictionaryPage.editingId !== ""
                                                    text: qsTr("Add wrong form")
                                                    enabled: !backend.memoryLoading
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: dictionaryPage.addAlias()
                                                }
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Item { Layout.fillWidth: true }
                                            Button {
                                                visible: dictionaryPage.editingId !== ""
                                                text: qsTr("Cancel")
                                                flat: true
                                                focusPolicy: Qt.NoFocus
                                                Material.roundedScale: theme.radius
                                                onClicked: dictionaryPage.resetForm()
                                            }
                                            PrimaryButton {
                                                id: dictionarySubmitButton
                                                objectName: "dictionarySubmitButton"
                                                text: dictionaryPage.editingId !== ""
                                                      ? qsTr("Save changes")
                                                      : qsTr("Add word")
                                                enabled: !backend.memoryLoading
                                                onClicked: dictionaryPage.submitForm()
                                            }
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Your words")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                Label {
                                    visible: backend.memoryLoading && backend.dictionaryTerms.length === 0
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Loading dictionary…")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                ColumnLayout {
                                    visible: !backend.memoryLoading && backend.dictionaryTerms.length === 0
                                             && backend.memoryError === ""
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("No words yet")
                                        font.pixelSize: 15
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Add a name or word above so Kivi spells it your way.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Repeater {
                                    model: backend.dictionaryTerms
                                    delegate: Rectangle {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: dictionaryCardColumn.implicitHeight + 32
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                        radius: Math.min(12, theme.radius)

                                        ColumnLayout {
                                            id: dictionaryCardColumn
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 16
                                            spacing: 8

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: modelData.canonicalWords || ""
                                                    font.pixelSize: 15
                                                    wrapMode: Text.Wrap
                                                }
                                                Button {
                                                    visible: !modelData.readOnly
                                                    text: qsTr("Edit")
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: dictionaryPage.beginEdit(modelData)
                                                }
                                                Button {
                                                    visible: !modelData.readOnly
                                                    text: qsTr("Delete")
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: {
                                                        win.pendingMemoryId = modelData.id || "";
                                                        confirmDialog.clearAll = false;
                                                        confirmDialog.shortcutDelete = false;
                                                        confirmDialog.memoryForget = false;
                                                        confirmDialog.dictionaryDelete = true;
                                                        confirmDialog.open();
                                                    }
                                                }
                                            }
                                            Label {
                                                visible: (modelData.description || "") !== ""
                                                         && modelData.description !== modelData.canonicalWords
                                                Layout.fillWidth: true
                                                text: modelData.description || ""
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 10
                                                Label {
                                                    text: win.categoryLabel(modelData.category || "other")
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                                Label {
                                                    visible: modelData.usage > 0
                                                    text: qsTr("Used %1 times").arg(modelData.usage || 0)
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                                Label {
                                                    visible: modelData.readOnly === true
                                                    text: qsTr("Shared")
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                                Item { Layout.fillWidth: true }
                                            }
                                            Label {
                                                visible: (modelData.wrongForms || []).length > 0
                                                Layout.fillWidth: true
                                                text: qsTr("Also heard as: %1")
                                                      .arg(dictionaryPage.wrongFormList(modelData.wrongForms || []))
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Memory
                Item {
                    id: memoryPage
                    objectName: "memoryPage"

                    Flickable {
                        id: memoryFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: memoryColumn.implicitHeight + 64
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: memoryColumn
                            readonly property int sideMargin: 32
                            x: Math.max(sideMargin, (memoryFlick.width - width) / 2)
                            y: sideMargin
                            width: Math.min(960, Math.max(0, memoryFlick.width - 2 * sideMargin))
                            spacing: 20

                            Label {
                                text: qsTr("Memory")
                                font.pixelSize: 32
                                font.family: theme.displayFont
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("What Kivi remembers from your corrections and dictionary.")
                                color: win.muted
                                wrapMode: Text.Wrap
                            }

                            Rectangle {
                                visible: !backend.signedIn
                                Layout.fillWidth: true
                                implicitHeight: signedOutMemory.implicitHeight + 48
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: signedOutMemory
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 8
                                    Image {
                                        Layout.alignment: Qt.AlignHCenter
                                        source: "qrc:/brand/kivi-bird.png"
                                        sourceSize.width: 64
                                        sourceSize.height: 60
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Sign in to manage memory.")
                                        font.pixelSize: 16
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Memory syncs with your Sarvam account.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                            }

                            ColumnLayout {
                                visible: backend.signedIn
                                Layout.fillWidth: true
                                spacing: 20

                                Rectangle {
                                    visible: backend.memoryError !== ""
                                    Layout.fillWidth: true
                                    implicitHeight: memoryErrorRow.implicitHeight + 20
                                    color: "transparent"
                                    border.color: win.danger
                                    radius: Math.min(8, theme.radius)
                                    RowLayout {
                                        id: memoryErrorRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 8
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Memory request failed: %1").arg(backend.memoryError)
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }
                                        Button {
                                            text: qsTr("Reload")
                                            flat: true
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.refreshMemory()
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Remembered")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                Label {
                                    visible: backend.memoryLoading && backend.memoryItems.length === 0
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Loading memory…")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                ColumnLayout {
                                    visible: !backend.memoryLoading && backend.memoryItems.length === 0
                                             && backend.memoryError === ""
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Nothing remembered yet")
                                        font.pixelSize: 15
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Teach Kivi a word in Dictionary, or let it learn from your corrections.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                                Repeater {
                                    model: backend.memoryItems
                                    delegate: Rectangle {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: memoryCardColumn.implicitHeight + 32
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                        radius: Math.min(12, theme.radius)

                                        ColumnLayout {
                                            id: memoryCardColumn
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 16
                                            spacing: 8

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: modelData.canonicalWords || ""
                                                    font.pixelSize: 15
                                                    wrapMode: Text.Wrap
                                                }
                                                Button {
                                                    visible: !modelData.readOnly
                                                    text: qsTr("Forget")
                                                    flat: true
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: {
                                                        win.pendingMemoryId = modelData.id || "";
                                                        confirmDialog.clearAll = false;
                                                        confirmDialog.shortcutDelete = false;
                                                        confirmDialog.dictionaryDelete = false;
                                                        confirmDialog.memoryForget = true;
                                                        confirmDialog.open();
                                                    }
                                                }
                                            }
                                            Label {
                                                visible: (modelData.description || "") !== ""
                                                         && modelData.description !== modelData.canonicalWords
                                                Layout.fillWidth: true
                                                text: modelData.description || ""
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Label {
                                                visible: (modelData.scopeNames || "") !== ""
                                                Layout.fillWidth: true
                                                text: modelData.scopeNames || ""
                                                color: win.muted
                                                font.pixelSize: 11
                                            }
                                            Label {
                                                visible: (modelData.wrongForms || []).length > 0
                                                Layout.fillWidth: true
                                                text: qsTr("Also heard as: %1")
                                                      .arg(dictionaryPage.wrongFormList(modelData.wrongForms || []))
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Learn from corrections")
                                                    color: win.muted
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 12
                                                }
                                                Switch {
                                                    checked: modelData.learningEnabled === true
                                                    enabled: !backend.memoryLoading && !modelData.readOnly
                                                    Material.roundedScale: theme.radius
                                                    onToggled: backend.setMemoryLearning(modelData.id || "", checked)
                                                }
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    visible: backend.memoryTombstones.length > 0
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Label {
                                        text: qsTr("Forgotten")
                                        color: win.muted
                                        font.pixelSize: 13
                                    }
                                    Repeater {
                                        model: backend.memoryTombstones
                                        delegate: Rectangle {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            implicitHeight: tombstoneRow.implicitHeight + 24
                                            color: theme.colors.surface1 || theme.background
                                            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                            radius: Math.min(12, theme.radius)
                                            RowLayout {
                                                id: tombstoneRow
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                anchors.margins: 12
                                                spacing: 8
                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Label {
                                                        text: modelData.canonicalWords || ""
                                                        font.pixelSize: 14
                                                        wrapMode: Text.Wrap
                                                    }
                                                    Label {
                                                        visible: (modelData.reason || "") !== ""
                                                        text: modelData.reason || ""
                                                        color: win.muted
                                                        font.pixelSize: 11
                                                    }
                                                }
                                                Button {
                                                    text: qsTr("Restore")
                                                    flat: true
                                                    enabled: !backend.memoryLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.restoreMemoryTombstone(modelData.id || "")
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Styles
                Item {
                    id: stylesPage
                    objectName: "stylesPage"
                    property string pendingRuleText: ""
                    property string pendingRuleScope: ""
                    property string ruleScope: "everywhere"
                    property var inheritedOverrides: ({})
                    readonly property var ruleScopeOption: win.findStyleRuleScope(ruleScope)

                    Connections {
                        target: backend
                        function onStylesChanged() {
                            if (backend.stylesLoading)
                                return;
                            const options = win.styleRuleScopeOptions();
                            let found = false;
                            for (let i = 0; i < options.length; ++i) {
                                if (options[i].value === stylesPage.ruleScope) {
                                    found = true;
                                    break;
                                }
                            }
                            if (!found)
                                stylesPage.ruleScope = "everywhere";
                            if (stylesPage.inheritedOverrides
                                    && Object.keys(stylesPage.inheritedOverrides).length > 0)
                                stylesPage.inheritedOverrides = ({});
                            if (stylesPage.pendingRuleText === "")
                                return;
                            if (backend.stylesError === ""
                                    && stylesPage.pendingRuleScope === stylesPage.ruleScope
                                    && styleRuleField.text.trim() === stylesPage.pendingRuleText)
                                styleRuleField.text = "";
                            stylesPage.pendingRuleText = "";
                            stylesPage.pendingRuleScope = "";
                        }
                    }

                    Flickable {
                        id: stylesFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: stylesColumn.implicitHeight + 64
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: stylesColumn
                            readonly property int sideMargin: 32
                            x: Math.max(sideMargin, (stylesFlick.width - width) / 2)
                            y: sideMargin
                            width: Math.min(960, Math.max(0, stylesFlick.width - 2 * sideMargin))
                            spacing: 20

                            Label {
                                text: qsTr("Styles")
                                font.pixelSize: 32
                                font.family: theme.displayFont
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Choose how Kivi writes in each app")
                                color: win.muted
                                wrapMode: Text.Wrap
                            }

                            Rectangle {
                                visible: !backend.signedIn
                                Layout.fillWidth: true
                                implicitHeight: signedOutStyles.implicitHeight + 48
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: signedOutStyles
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 8
                                    Image {
                                        Layout.alignment: Qt.AlignHCenter
                                        source: "qrc:/brand/kivi-bird.png"
                                        sourceSize.width: 64
                                        sourceSize.height: 60
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Sign in to manage styles.")
                                        font.pixelSize: 16
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Your per-app styles sync with your Sarvam account.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                            }

                            ColumnLayout {
                                visible: backend.signedIn
                                Layout.fillWidth: true
                                spacing: 20

                                Rectangle {
                                    visible: backend.stylesError !== ""
                                    Layout.fillWidth: true
                                    implicitHeight: stylesErrorRow.implicitHeight + 20
                                    color: "transparent"
                                    border.color: win.danger
                                    radius: Math.min(8, theme.radius)
                                    RowLayout {
                                        id: stylesErrorRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 10
                                        spacing: 8
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Styles request failed: %1").arg(backend.stylesError)
                                            color: win.danger
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }
                                        Button {
                                            text: qsTr("Reload")
                                            flat: true
                                            focusPolicy: Qt.NoFocus
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.refreshStyles()
                                        }
                                    }
                                }

                                Label {
                                    visible: backend.stylesLoading && backend.stylesPersonas.length === 0
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Loading styles…")
                                    color: win.muted
                                    font.pixelSize: 13
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: scriptContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: scriptContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 10

                                        Label {
                                            text: qsTr("Script")
                                            font.pixelSize: 16
                                            font.family: theme.displayFont
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Use the original script, or write the same words in roman letters")
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 12
                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Write in roman letters")
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 14
                                            }
                                            Switch {
                                                id: romanizeSwitch
                                                objectName: "romanizeSwitch"
                                                Accessible.name: qsTr("Write in roman letters")
                                                checked: backend.stylesRomanize
                                                enabled: backend.stylesLoaded && !backend.stylesLoading
                                                Material.roundedScale: theme.radius
                                                onToggled: backend.setRomanize(checked)
                                            }
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Your styles")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                Label {
                                    visible: backend.stylesLoaded && backend.stylesPersonas.length === 0
                                    Layout.fillWidth: true
                                    text: qsTr("Your styles will appear here")
                                    color: win.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 13
                                }
                                Repeater {
                                    id: stylesPersonasRepeater
                                    objectName: "stylesPersonasRepeater"
                                    model: backend.stylesPersonas
                                    delegate: Rectangle {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: personaCard.implicitHeight + 32
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                        radius: Math.min(12, theme.radius)

                                        ColumnLayout {
                                            id: personaCard
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 16
                                            spacing: 10

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: modelData.displayName || modelData.slug || ""
                                                    font.pixelSize: 18
                                                    font.family: theme.displayFont
                                                    wrapMode: Text.Wrap
                                                }
                                                Label {
                                                    visible: modelData.isGlobal === true
                                                    text: qsTr("Default")
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                            }

                                            GridLayout {
                                                id: personaCardsRow
                                                readonly property real rowWidth: width
                                                Layout.fillWidth: true
                                                columns: rowWidth >= 420 ? 3 : 1
                                                columnSpacing: 8
                                                rowSpacing: 8

                                                Button {
                                                    id: standardStyleButton
                                                    Layout.fillWidth: true
                                                    text: qsTr("Standard")
                                                    highlighted: modelData.activeCard === "standard"
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.setStylePersonaCard(modelData.slug, "standard")
                                                    background: Rectangle {
                                                        color: standardStyleButton.highlighted
                                                               ? (theme.colors.accentWash || theme.colors.sideRowSelected || theme.colors.selection)
                                                               : (standardStyleButton.hovered
                                                                  ? (theme.colors.sideRowHover || theme.colors.surface2)
                                                                  : (theme.colors.surface2 || theme.colors.background))
                                                        border.width: 1
                                                        border.color: standardStyleButton.highlighted
                                                                      ? theme.accent
                                                                      : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                                        radius: Math.min(8, theme.radius)
                                                    }
                                                    contentItem: Label {
                                                        text: standardStyleButton.text
                                                        font: standardStyleButton.font
                                                        color: !standardStyleButton.enabled
                                                               ? win.muted
                                                               : standardStyleButton.highlighted
                                                                 ? (theme.colors.accentText || theme.accent)
                                                                 : theme.foreground
                                                        horizontalAlignment: Text.AlignHCenter
                                                        verticalAlignment: Text.AlignVCenter
                                                    }
                                                }
                                                Button {
                                                    id: formalStyleButton
                                                    Layout.fillWidth: true
                                                    text: qsTr("Formal")
                                                    highlighted: modelData.activeCard === "formal"
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.setStylePersonaCard(modelData.slug, "formal")
                                                    background: Rectangle {
                                                        color: formalStyleButton.highlighted
                                                               ? (theme.colors.accentWash || theme.colors.sideRowSelected || theme.colors.selection)
                                                               : (formalStyleButton.hovered
                                                                  ? (theme.colors.sideRowHover || theme.colors.surface2)
                                                                  : (theme.colors.surface2 || theme.colors.background))
                                                        border.width: 1
                                                        border.color: formalStyleButton.highlighted
                                                                      ? theme.accent
                                                                      : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                                        radius: Math.min(8, theme.radius)
                                                    }
                                                    contentItem: Label {
                                                        text: formalStyleButton.text
                                                        font: formalStyleButton.font
                                                        color: !formalStyleButton.enabled
                                                               ? win.muted
                                                               : formalStyleButton.highlighted
                                                                 ? (theme.colors.accentText || theme.accent)
                                                                 : theme.foreground
                                                        horizontalAlignment: Text.AlignHCenter
                                                        verticalAlignment: Text.AlignVCenter
                                                    }
                                                }
                                                Button {
                                                    id: customStyleButton
                                                    Layout.fillWidth: true
                                                    text: qsTr("Custom")
                                                    highlighted: modelData.activeCard === "custom"
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.setStylePersonaCard(modelData.slug, "custom")
                                                    background: Rectangle {
                                                        color: customStyleButton.highlighted
                                                               ? (theme.colors.accentWash || theme.colors.sideRowSelected || theme.colors.selection)
                                                               : (customStyleButton.hovered
                                                                  ? (theme.colors.sideRowHover || theme.colors.surface2)
                                                                  : (theme.colors.surface2 || theme.colors.background))
                                                        border.width: 1
                                                        border.color: customStyleButton.highlighted
                                                                      ? theme.accent
                                                                      : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                                        radius: Math.min(8, theme.radius)
                                                    }
                                                    contentItem: Label {
                                                        text: customStyleButton.text
                                                        font: customStyleButton.font
                                                        color: !customStyleButton.enabled
                                                               ? win.muted
                                                               : customStyleButton.highlighted
                                                                 ? (theme.colors.accentText || theme.accent)
                                                                 : theme.foreground
                                                        horizontalAlignment: Text.AlignHCenter
                                                        verticalAlignment: Text.AlignVCenter
                                                    }
                                                }
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.activeCard === "formal"
                                                      ? qsTr("Polished and professional")
                                                      : modelData.activeCard === "custom"
                                                        ? qsTr("Uses your custom rules")
                                                        : qsTr("Clean, direct writing")
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            ColumnLayout {
                                                visible: (modelData.rules || []).length > 0
                                                Layout.fillWidth: true
                                                spacing: 4
                                                Repeater {
                                                    model: modelData.rules || []
                                                    delegate: Label {
                                                        required property var modelData
                                                        Layout.fillWidth: true
                                                        text: "• " + (modelData.text || "")
                                                        color: win.muted
                                                        wrapMode: Text.Wrap
                                                        font.pixelSize: 12
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Writing rules")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: styleRulesContent.implicitHeight + 32
                                    color: theme.colors.surface1 || theme.background
                                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                    radius: Math.min(12, theme.radius)

                                    ColumnLayout {
                                        id: styleRulesContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 16
                                        spacing: 10

                                        Label {
                                            text: qsTr("Rules apply to")
                                            color: win.muted
                                            font.pixelSize: 12
                                        }
                                        ComboBox {
                                            id: styleRuleScopeBox
                                            objectName: "styleRuleScopeBox"
                                            Layout.fillWidth: true
                                            Layout.maximumWidth: 420
                                            Accessible.name: qsTr("Rules apply to")
                                            model: win.styleRuleScopeOptions()
                                            textRole: "label"
                                            valueRole: "value"
                                            currentIndex: win.indexOfValue(win.styleRuleScopeOptions(), stylesPage.ruleScope)
                                            enabled: backend.stylesLoaded && !backend.stylesLoading
                                            Material.roundedScale: theme.radius
                                            onActivated: {
                                                const options = win.styleRuleScopeOptions();
                                                if (currentIndex < 0 || currentIndex >= options.length)
                                                    return;
                                                stylesPage.ruleScope = options[currentIndex].value;
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: stylesPage.ruleScopeOption.description || ""
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 12
                                        }
                                        Label {
                                            visible: backend.stylesLoaded
                                                     && (stylesPage.ruleScopeOption.rules || []).length === 0
                                            Layout.fillWidth: true
                                            text: qsTr("No writing rules yet")
                                            color: win.muted
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                        }
                                        Repeater {
                                            id: styleRulesRepeater
                                            objectName: "styleRulesRepeater"
                                            model: stylesPage.ruleScopeOption.rules || []
                                            delegate: RowLayout {
                                                required property var modelData
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: "• " + (modelData.text || "")
                                                    wrapMode: Text.Wrap
                                                    font.pixelSize: 13
                                                }
                                                Button {
                                                    text: qsTr("Remove")
                                                    flat: true
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.removeScopedStyleRule(stylesPage.ruleScopeOption.scope,
                                                                                              stylesPage.ruleScopeOption.id || "",
                                                                                              modelData.id || "")
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            TextField {
                                                id: styleRuleField
                                                objectName: "styleRuleField"
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("Add a writing rule")
                                                Accessible.name: qsTr("Add a writing rule")
                                                maximumLength: 750
                                                enabled: backend.stylesLoaded && !backend.stylesLoading
                                                Material.roundedScale: theme.radius
                                            }
                                            PrimaryButton {
                                                id: addStyleRuleButton
                                                objectName: "addStyleRuleButton"
                                                text: qsTr("Add rule")
                                                enabled: backend.stylesLoaded && !backend.stylesLoading
                                                         && styleRuleField.text.trim() !== ""
                                                         && (stylesPage.ruleScopeOption.rules || []).length < 6
                                                onClicked: {
                                                    stylesPage.pendingRuleText = styleRuleField.text.trim();
                                                    stylesPage.pendingRuleScope = stylesPage.ruleScope;
                                                    backend.addScopedStyleRule(stylesPage.ruleScopeOption.scope,
                                                                               stylesPage.ruleScopeOption.id || "",
                                                                               styleRuleField.text);
                                                }
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Up to 6 rules")
                                            color: win.muted
                                            font.pixelSize: 11
                                        }
                                        ColumnLayout {
                                            id: styleInheritedRulesSection
                                            objectName: "styleInheritedRulesSection"
                                            visible: stylesPage.ruleScopeOption.scope === "app"
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Label {
                                                text: qsTr("Inherited rules")
                                                font.pixelSize: 15
                                                font.family: theme.displayFont
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Turn inherited rules on or off for %1. Changes apply only in %1.")
                                                      .arg(stylesPage.ruleScopeOption.name
                                                           || stylesPage.ruleScopeOption.id || "")
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Label {
                                                visible: stylesPage.ruleScopeOption.scope === "app"
                                                         && win.styleInheritedRules(stylesPage.ruleScopeOption.id || "").length === 0
                                                Layout.fillWidth: true
                                                text: qsTr("No inherited rules to toggle.")
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 12
                                            }
                                            Repeater {
                                                id: styleInheritedRulesRepeater
                                                objectName: "styleInheritedRulesRepeater"
                                                model: stylesPage.ruleScopeOption.scope === "app"
                                                       ? win.styleInheritedRules(stylesPage.ruleScopeOption.id || "")
                                                       : []
                                                delegate: RowLayout {
                                                    required property var modelData
                                                    Layout.fillWidth: true
                                                    spacing: 8
                                                    ColumnLayout {
                                                        Layout.fillWidth: true
                                                        spacing: 1
                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: modelData.text || ""
                                                            wrapMode: Text.Wrap
                                                            font.pixelSize: 13
                                                            opacity: modelData.excluded ? 0.6 : 1.0
                                                        }
                                                        Label {
                                                            Layout.fillWidth: true
                                                            text: modelData.source || ""
                                                            color: win.muted
                                                            font.pixelSize: 11
                                                        }
                                                        Label {
                                                            visible: modelData.excluded === true
                                                            text: qsTr("Off in this app")
                                                            color: win.muted
                                                            font.pixelSize: 11
                                                        }
                                                    }
                                                    Switch {
                                                        checked: !modelData.excluded
                                                        Accessible.name: qsTr("Use %1 in this app").arg(modelData.text || "")
                                                        enabled: backend.stylesLoaded && !backend.stylesLoading
                                                        Material.roundedScale: theme.radius
                                                        onToggled: win.setStyleInheritedRule(stylesPage.ruleScopeOption.id || "",
                                                                                            modelData.id || "", checked)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Your apps")
                                    color: win.muted
                                    font.pixelSize: 13
                                }
                                TextField {
                                    id: styleAppSearchField
                                    objectName: "styleAppSearchField"
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 420
                                    placeholderText: qsTr("Search apps")
                                    Accessible.name: qsTr("Search apps")
                                    enabled: backend.stylesLoaded
                                    onTextChanged: win.styleAppQuery = text
                                    Material.roundedScale: theme.radius
                                }
                                Label {
                                    visible: backend.stylesLoaded && win.filteredStyleApps().length === 0
                                    Layout.fillWidth: true
                                    text: win.styleAppQuery.trim() !== "" ? qsTr("No apps match that search")
                                                                           : qsTr("Your writing apps will appear here")
                                    color: win.muted
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 13
                                }
                                Repeater {
                                    id: stylesAppsRepeater
                                    objectName: "stylesAppsRepeater"
                                    model: win.filteredStyleApps()
                                    delegate: Rectangle {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: styleAppContent.implicitHeight + 24
                                        color: theme.colors.surface1 || theme.background
                                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                        radius: Math.min(12, theme.radius)

                                        ColumnLayout {
                                            id: styleAppContent
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 12
                                            spacing: 10

                                            GridLayout {
                                                id: styleAppRow
                                                Layout.fillWidth: true
                                                columns: width >= 560 ? 2 : 1
                                                columnSpacing: 24
                                                rowSpacing: 8

                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.name || modelData.bundleId || ""
                                                        font.pixelSize: 15
                                                        wrapMode: Text.Wrap
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: modelData.bundleId || ""
                                                        color: win.muted
                                                        elide: Text.ElideMiddle
                                                        font.pixelSize: 11
                                                    }
                                                }
                                                ComboBox {
                                                    Layout.preferredWidth: 260
                                                    Layout.fillWidth: styleAppRow.columns === 1
                                                    Accessible.name: qsTr("Style for %1").arg(modelData.name || modelData.bundleId || "")
                                                    model: win.stylePersonaOptions()
                                                    textRole: "label"
                                                    valueRole: "value"
                                                    currentIndex: win.indexOfValue(win.stylePersonaOptions(), modelData.personaSlug)
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    Material.roundedScale: theme.radius
                                                    onActivated: {
                                                        const options = win.stylePersonaOptions();
                                                        if (currentIndex < 0 || currentIndex >= options.length)
                                                            return;
                                                        const chosen = options[currentIndex];
                                                        if (chosen.value !== modelData.personaSlug)
                                                            backend.assignStyleApp(modelData.bundleId || "", chosen.value,
                                                                                   modelData.personaSlug || "");
                                                    }
                                                }
                                            }

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Label {
                                                    text: qsTr("Tone")
                                                    color: win.muted
                                                    font.pixelSize: 12
                                                }
                                                ComboBox {
                                                    id: styleAppToneBox
                                                    objectName: "styleAppToneBox"
                                                    Layout.preferredWidth: 260
                                                    Layout.fillWidth: true
                                                    Layout.maximumWidth: 320
                                                    Accessible.name: qsTr("Tone for %1")
                                                              .arg(modelData.name || modelData.bundleId || "")
                                                    model: win.styleAppToneOptions(modelData.personaCard || "standard")
                                                    textRole: "label"
                                                    valueRole: "value"
                                                    currentIndex: win.indexOfValue(win.styleAppToneOptions(modelData.personaCard || "standard"),
                                                                                   modelData.overrideCard || "")
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    Material.roundedScale: theme.radius
                                                    onActivated: {
                                                        const options = win.styleAppToneOptions(modelData.personaCard || "standard");
                                                        if (currentIndex < 0 || currentIndex >= options.length)
                                                            return;
                                                        const chosen = options[currentIndex];
                                                        const current = modelData.overrideCard || "";
                                                        if (chosen.value === current)
                                                            return;
                                                        if (chosen.value === "")
                                                            backend.resetStyleApp(modelData.bundleId || "");
                                                        else
                                                            backend.setStyleAppTone(modelData.bundleId || "",
                                                                                    modelData.personaSlug || "global",
                                                                                    chosen.value);
                                                    }
                                                }
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: win.styleAppOwnSummary(modelData)
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 11
                                            }
                                            Label {
                                                visible: backend.stylesUndoResetBundleId === modelData.bundleId
                                                Layout.fillWidth: true
                                                text: qsTr("%1 now uses %2 settings")
                                                      .arg(modelData.name || modelData.bundleId || "")
                                                      .arg(win.styleAppPersonaName(modelData))
                                                color: win.muted
                                                wrapMode: Text.Wrap
                                                font.pixelSize: 11
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                visible: modelData.hasOwnStyle === true
                                                         || (backend.stylesUndoResetBundleId === modelData.bundleId
                                                             && backend.stylesUndoResetAvailable)
                                                Button {
                                                    id: styleAppResetButton
                                                    objectName: "styleAppResetButton"
                                                    visible: modelData.hasOwnStyle === true
                                                    text: qsTr("Reset")
                                                    flat: true
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.resetStyleApp(modelData.bundleId || "")
                                                }
                                                Button {
                                                    id: styleAppUndoResetButton
                                                    objectName: "styleAppUndoResetButton"
                                                    visible: backend.stylesUndoResetBundleId === modelData.bundleId
                                                             && backend.stylesUndoResetAvailable
                                                    text: qsTr("Undo reset")
                                                    flat: true
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.undoStyleAppReset(modelData.bundleId || "")
                                                }
                                                Button {
                                                    id: styleAppUseAcrossButton
                                                    objectName: "styleAppUseAcrossButton"
                                                    visible: modelData.hasOwnStyle === true
                                                    text: qsTr("Use across %1")
                                                          .arg(win.styleAppPersonaName(modelData))
                                                    flat: true
                                                    enabled: backend.stylesLoaded && !backend.stylesLoading
                                                    focusPolicy: Qt.NoFocus
                                                    Material.roundedScale: theme.radius
                                                    onClicked: {
                                                        confirmDialog.styleApply = true;
                                                        confirmDialog.styleApplyAppBundleId = modelData.bundleId || "";
                                                        confirmDialog.styleApplyAppName = modelData.name || modelData.bundleId || "";
                                                        confirmDialog.styleApplyPersonaName = win.styleAppPersonaName(modelData);
                                                        confirmDialog.open();
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Clipboard
                Item {
                    id: clipboardPage
                    objectName: "clipboardPage"
                    property string filter: "all"
                    property string query: ""
                    property string copiedId: ""
                    readonly property bool historyEnabled: backend.signedIn && backend.clipboardHistory
                    readonly property var filteredRows: win.clipboardRowsFor(clipboardPage.filter, clipboardPage.query)

                    function copyRow(row) {
                        if (!row || !row.text)
                            return;
                        backend.copyClip(row.text);
                        clipboardPage.copiedId = row.id || "";
                        copiedTimer.restart();
                    }

                    function requestForget(row) {
                        win.pendingClipboardText = row && row.text ? row.text : "";
                        confirmDialog.clipboardForget = true;
                        confirmDialog.clipboardClearAll = false;
                        confirmDialog.open();
                    }

                    Timer {
                        id: copiedTimer
                        interval: 1100
                        repeat: false
                        onTriggered: clipboardPage.copiedId = ""
                    }

                    Flickable {
                        id: clipboardFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: clipboardColumn.implicitHeight + 64
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: clipboardColumn
                            readonly property int sideMargin: 32
                            x: Math.max(sideMargin, (clipboardFlick.width - width) / 2)
                            y: sideMargin
                            width: Math.min(960, Math.max(0, clipboardFlick.width - 2 * sideMargin))
                            spacing: 20

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: qsTr("Clipboard")
                                    font.pixelSize: 32
                                    font.family: theme.displayFont
                                }
                                Item { Layout.fillWidth: true }
                                Button {
                                    id: clipboardRefreshButton
                                    objectName: "clipboardRefreshButton"
                                    text: qsTr("Refresh")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.refreshClipboard()
                                }
                                Button {
                                    id: clipboardClearButton
                                    objectName: "clipboardClearButton"
                                    text: qsTr("Clear all")
                                    flat: true
                                    enabled: clipboardPage.historyEnabled && backend.clipboardRows.length > 0
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: {
                                        confirmDialog.clipboardClearAll = true;
                                        confirmDialog.clipboardForget = false;
                                        confirmDialog.open();
                                    }
                                }
                            }

                            Label {
                                id: clipboardErrorLabel
                                objectName: "clipboardErrorLabel"
                                Layout.fillWidth: true
                                visible: backend.clipboardError !== ""
                                text: backend.clipboardError
                                color: win.danger
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }

                            TextField {
                                id: clipboardSearchField
                                objectName: "clipboardSearchField"
                                visible: clipboardPage.historyEnabled
                                Layout.fillWidth: true
                                Layout.maximumWidth: 420
                                placeholderText: qsTr("Search clipboard")
                                Accessible.name: qsTr("Search clipboard")
                                Material.roundedScale: theme.radius
                                onTextEdited: clipboardPage.query = text
                                onAccepted: clipboardPage.query = text
                            }

                            RowLayout {
                                visible: clipboardPage.historyEnabled
                                Layout.fillWidth: true
                                spacing: 8

                                Button {
                                    id: clipboardFilterAll
                                    objectName: "clipboardFilterAll"
                                    text: qsTr("All")
                                    Accessible.name: qsTr("All")
                                    highlighted: clipboardPage.filter === "all"
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: clipboardPage.filter = "all"
                                }
                                Button {
                                    id: clipboardFilterKivi
                                    objectName: "clipboardFilterKivi"
                                    text: "Kivi"
                                    Accessible.name: "Kivi"
                                    highlighted: clipboardPage.filter === "kivi"
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: clipboardPage.filter = "kivi"
                                }
                                Button {
                                    id: clipboardFilterGeneral
                                    objectName: "clipboardFilterGeneral"
                                    text: qsTr("General")
                                    Accessible.name: qsTr("General")
                                    highlighted: clipboardPage.filter === "general"
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: clipboardPage.filter = "general"
                                }
                            }

                            Rectangle {
                                id: clipboardSignedOutState
                                objectName: "clipboardSignedOutState"
                                visible: !backend.signedIn
                                Layout.fillWidth: true
                                implicitHeight: clipboardSignedOutContent.implicitHeight + 64
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: clipboardSignedOutContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 10

                                    Image {
                                        Layout.alignment: Qt.AlignHCenter
                                        source: "qrc:/brand/kivi-bird.png"
                                        sourceSize.width: 64
                                        sourceSize.height: 60
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Sign in to manage clipboard history.")
                                        font.pixelSize: 16
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Clipboard history is tied to your Sarvam account")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                }
                            }

                            Rectangle {
                                id: clipboardDisabledState
                                objectName: "clipboardDisabledState"
                                visible: backend.signedIn && !backend.clipboardHistory
                                Layout.fillWidth: true
                                implicitHeight: clipboardDisabledContent.implicitHeight + 64
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: clipboardDisabledContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 10

                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Clipboard history is off")
                                        font.pixelSize: 18
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 420
                                        Layout.alignment: Qt.AlignHCenter
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Turn on Clipboard history in Settings > Privacy & data to keep a searchable history of your dictations and copies.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                    Button {
                                        id: clipboardOpenSettingsButton
                                        objectName: "clipboardOpenSettingsButton"
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("Open settings")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: win.page = 2
                                    }
                                }
                            }

                            Label {
                                id: clipboardLoadingLabel
                                objectName: "clipboardLoadingLabel"
                                visible: clipboardPage.historyEnabled && backend.clipboardLoading
                                         && backend.clipboardRows.length === 0
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("Loading clipboard…")
                                color: win.muted
                                font.pixelSize: 13
                            }

                            Rectangle {
                                id: clipboardEmptyState
                                objectName: "clipboardEmptyState"
                                visible: clipboardPage.historyEnabled && !backend.clipboardLoading
                                         && clipboardPage.filteredRows.length === 0 && backend.clipboardError === ""
                                Layout.fillWidth: true
                                implicitHeight: clipboardEmptyContent.implicitHeight + 64
                                color: theme.colors.surface1 || theme.background
                                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                                radius: Math.min(12, theme.radius)

                                ColumnLayout {
                                    id: clipboardEmptyContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 24
                                    spacing: 10

                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 13
                                        text: clipboardPage.query.trim().length > 0 || clipboardPage.filter !== "all"
                                              ? qsTr("No matching clips")
                                              : qsTr("Nothing here yet. Dictate or copy something.")
                                    }
                                    Label {
                                        visible: clipboardPage.query.trim().length > 0 || clipboardPage.filter !== "all"
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: qsTr("Try another search or choose All.")
                                        color: win.muted
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 12
                                    }
                                    Button {
                                        id: clipboardClearSearchButton
                                        objectName: "clipboardClearSearchButton"
                                        visible: clipboardPage.query.length > 0
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("Clear search")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        onClicked: {
                                            clipboardSearchField.text = "";
                                            clipboardPage.query = "";
                                        }
                                    }
                                }
                            }

                            Repeater {
                                id: clipboardRowsRepeater
                                objectName: "clipboardRowsRepeater"
                                model: clipboardPage.historyEnabled ? clipboardPage.filteredRows : []

                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Button {
                                        id: clipboardRowButton
                                        objectName: "clipboardRowButton"
                                        Layout.fillWidth: true
                                        implicitHeight: clipboardRowContent.implicitHeight + 24
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        Accessible.name: qsTr("Copy clip: %1").arg(win.clipboardPreview(modelData.text))
                                        background: Rectangle {
                                            color: theme.colors.surface1 || theme.background
                                            border.color: theme.colors.border1 || theme.colors.selection
                                            radius: Math.min(8, theme.radius)
                                        }
                                        contentItem: ColumnLayout {
                                            id: clipboardRowContent
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.leftMargin: 14
                                            anchors.rightMargin: 14
                                            anchors.topMargin: 12
                                            spacing: 6

                                            Label {
                                                Layout.fillWidth: true
                                                text: win.clipboardPreview(modelData.text)
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 3
                                                elide: Text.ElideRight
                                                font.pixelSize: 14
                                                horizontalAlignment: Text.AlignLeft
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8

                                                Label {
                                                    text: modelData.source === "kivi" ? "Kivi"
                                                          : modelData.source === "clubbed" ? qsTr("Kivi + clipboard")
                                                          : qsTr("Clipboard")
                                                    color: win.muted
                                                    font.pixelSize: 11
                                                }
                                                Item { Layout.fillWidth: true }
                                                Label {
                                                    objectName: "clipboardRowStatus"
                                                    text: clipboardPage.copiedId === modelData.id
                                                          ? qsTr("Copied")
                                                          : win.clipboardAge(modelData.createdAt)
                                                    color: clipboardPage.copiedId === modelData.id
                                                           ? (theme.colors.accentText || theme.accent)
                                                           : win.muted
                                                    font.pixelSize: 11
                                                }
                                            }
                                        }
                                        onClicked: clipboardPage.copyRow(modelData)
                                    }

                                    Button {
                                        id: clipboardForgetButton
                                        objectName: "clipboardForgetButton"
                                        text: qsTr("Forget")
                                        flat: true
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        Accessible.name: qsTr("Forget clip: %1").arg(win.clipboardPreview(modelData.text))
                                        onClicked: clipboardPage.requestForget(modelData)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.colors.surface1 || theme.background
            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
            border.width: 1
            radius: Math.min(14, theme.radius)
        }

        ColumnLayout {
            spacing: 12
            implicitWidth: Math.min(420, win.width - 96)
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Shortcuts")
                font.pixelSize: 20
                font.family: theme.displayFont
            }

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Start or stop dictation") },
                    { keys: "1-8", action: qsTr("Record, history, settings, shortcuts, dictionary, memory, styles, clipboard") },
                    { keys: "Esc", action: qsTr("Cancel dictation") },
                    { keys: "Alt+Space", action: qsTr("Toggle dictation in any app") },
                    { keys: "Right Alt", action: qsTr("Hold to talk in any app") },
                    { keys: "Super+Alt+E", action: qsTr("Edit selected text with Hey Kivi") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 16

                    Item {
                        Layout.preferredWidth: 132
                        implicitHeight: 24

                        Keycap {
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            label: modelData.keys
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                    }
                }
            }
        }
    }

    Dialog {
        id: confirmDialog
        objectName: "confirmDialog"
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
                if (win.pendingClipboardText !== "")
                    backend.removeClipboardText(win.pendingClipboardText);
                win.pendingClipboardText = "";
            } else if (styleApply) {
                if (styleApplyAppBundleId !== "")
                    backend.applyStyleAppToStyle(styleApplyAppBundleId);
            } else if (privacyDelete) {
                backend.scheduleDeletion();
            } else if (dictionaryDelete || memoryForget) {
                if (win.pendingMemoryId !== "") {
                    if (dictionaryPage.editingId === win.pendingMemoryId)
                        dictionaryPage.resetForm();
                    backend.deleteDictionaryTerm(win.pendingMemoryId);
                }
                win.pendingMemoryId = "";
            } else if (shortcutDelete) {
                if (win.pendingShortcutId !== "") {
                    if (shortcutsPage.editingId === win.pendingShortcutId)
                        shortcutsPage.resetForm();
                    backend.deleteShortcut(win.pendingShortcutId);
                }
                win.pendingShortcutId = "";
            } else if (clearAll) {
                backend.clearHistory();
                if (historySearchField.text.length > 0)
                    backend.searchHistory(historySearchField.text);
            } else {
                if (win.pendingDeleteId !== "")
                    backend.deleteHistory(win.pendingDeleteId);
                win.pendingDeleteId = "";
                if (historySearchField.text.length > 0)
                    backend.searchHistory(historySearchField.text);
            }
        }
        onClosed: {
            clipboardClearAll = false;
            clipboardForget = false;
            win.pendingClipboardText = "";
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
}
