import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: stylesPage
    objectName: "stylesPage"
    required property var shell

    property string styleAppQuery: ""

    function stylePersonaOptions() {
        const options = [];
        for (let i = 0; i < stylesModel.personas.length; ++i) {
            const persona = stylesModel.personas[i];
            options.push({ label: persona.displayName, value: persona.slug });
        }
        return options;
    }

    function filteredStyleApps() {
        const query = stylesPage.styleAppQuery.trim().toLowerCase();
        if (query === "")
            return stylesModel.apps;
        const result = [];
        for (let i = 0; i < stylesModel.apps.length; ++i) {
            const app = stylesModel.apps[i];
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
            { label: qsTr("Inherited (%1)").arg(stylesPage.styleCardName(personaCard || "standard")), value: "" },
            { label: qsTr("Standard"), value: "standard" },
            { label: qsTr("Formal"), value: "formal" },
            { label: qsTr("Custom"), value: "custom" }
        ];
    }

    function styleAppByBundleId(bundleId) {
        for (let i = 0; i < stylesModel.apps.length; ++i) {
            const app = stylesModel.apps[i];
            if ((app.bundleId || "").toLowerCase() === (bundleId || "").toLowerCase())
                return app;
        }
        return null;
    }

    function styleAppPersonaName(app) {
        return (app && (app.personaName || app.personaSlug)) || qsTr("Other Apps");
    }

    function confirmUseAcross(app) {
        const bundleId = app && app.bundleId ? app.bundleId : "";
        const appName = (app && (app.name || app.bundleId)) || "";
        const personaName = stylesPage.styleAppPersonaName(app);
        shell.confirm({
            title: qsTr("Use across %1?").arg(personaName),
            body: qsTr("Kivi will copy %1's tone and custom rules to %2 and clear %1's own style. Apps in %2 will use them too. This can't be undone.")
                  .arg(appName).arg(personaName),
            acceptLabel: qsTr("Use across %1").arg(personaName),
            accept: function() {
                if (bundleId !== "")
                    stylesModel.applyAppToStyle(bundleId);
            }
        });
    }

    function styleAppOwnSummary(app) {
        if (!app)
            return "";
        const personaName = stylesPage.styleAppPersonaName(app);
        if (app.hasOwnStyle !== true) {
            return qsTr("Uses %1 settings (%2)")
                    .arg(personaName)
                    .arg(stylesPage.styleCardName(app.personaCard || "standard"));
        }
        const parts = [];
        if (app.overrideCard)
            parts.push(qsTr("Own tone: %1").arg(stylesPage.styleCardName(app.overrideCard)));
        else
            parts.push(qsTr("Inherited tone: %1").arg(stylesPage.styleCardName(app.personaCard || "standard")));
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
            rules: stylesModel.everywhereRules,
            revision: stylesModel.everywhereRulesRevision
        }];
        for (let i = 0; i < stylesModel.personas.length; ++i) {
            const persona = stylesModel.personas[i];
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
        for (let i = 0; i < stylesModel.apps.length; ++i) {
            const app = stylesModel.apps[i];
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
        const options = stylesPage.styleRuleScopeOptions();
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === key)
                return options[i];
        }
        return options[0];
    }

    function styleInheritedRules(bundleId) {
        const app = stylesPage.styleAppByBundleId(bundleId);
        if (!app)
            return [];
        const excluded = stylesPage.inheritedOverrides[bundleId] !== undefined
                ? stylesPage.inheritedOverrides[bundleId]
                : (app.excludedRuleIds || []);
        const result = [];
        const addRules = function(personaSlug, source) {
            for (let i = 0; i < stylesModel.personas.length; ++i) {
                const persona = stylesModel.personas[i];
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
        const app = stylesPage.styleAppByBundleId(bundleId);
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
        stylesModel.setInheritedRule(bundleId, ruleId, enabled);
    }

    property string pendingRuleText: ""
    property string pendingRuleScope: ""
    property string ruleScope: "everywhere"
    property var inheritedOverrides: ({})
    readonly property var ruleScopeOption: stylesPage.findStyleRuleScope(ruleScope)

    Connections {
        target: stylesModel
        function onChanged() {
            if (stylesModel.loading)
                return;
            const options = stylesPage.styleRuleScopeOptions();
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
            if (stylesModel.error === ""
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
                color: shell.muted
                wrapMode: Text.Wrap
            }

            Rectangle {
                visible: !accountModel.signedIn
                Layout.fillWidth: true
                implicitHeight: signedOutStyles.implicitHeight + 48
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Corners.panel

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
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                }
            }

            ColumnLayout {
                visible: accountModel.signedIn
                Layout.fillWidth: true
                spacing: 20

                Rectangle {
                    visible: stylesModel.error !== ""
                    Layout.fillWidth: true
                    implicitHeight: stylesErrorRow.implicitHeight + 20
                    color: "transparent"
                    border.color: shell.danger
                    radius: Corners.row
                    RowLayout {
                        id: stylesErrorRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 10
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Styles request failed: %1").arg(stylesModel.error)
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }
                        Button {
                            text: qsTr("Reload")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Corners.small
                            onClicked: stylesModel.refresh()
                        }
                    }
                }

                Label {
                    visible: stylesModel.loading && stylesModel.personas.length === 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Loading styles…")
                    color: shell.muted
                    font.pixelSize: 13
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: scriptContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Corners.frame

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
                            color: shell.muted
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
                                checked: stylesModel.romanize
                                enabled: stylesModel.loaded && !stylesModel.loading
                                Material.roundedScale: Material.FullScale
                                onToggled: stylesModel.setRomanize(checked)
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Your styles")
                    color: shell.muted
                    font.pixelSize: 13
                }
                Label {
                    visible: stylesModel.loaded && stylesModel.personas.length === 0
                    Layout.fillWidth: true
                    text: qsTr("Your styles will appear here")
                    color: shell.muted
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                Repeater {
                    id: stylesPersonasRepeater
                    objectName: "stylesPersonasRepeater"
                    model: stylesModel.personas
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: personaCard.implicitHeight + 32
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        radius: Corners.frame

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
                                    color: shell.muted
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
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.control
                                    onClicked: stylesModel.setPersonaCard(modelData.slug, "standard")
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
                                        radius: Corners.control
                                    }
                                    contentItem: Label {
                                        text: standardStyleButton.text
                                        font: standardStyleButton.font
                                        color: !standardStyleButton.enabled
                                               ? shell.muted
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
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.control
                                    onClicked: stylesModel.setPersonaCard(modelData.slug, "formal")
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
                                        radius: Corners.control
                                    }
                                    contentItem: Label {
                                        text: formalStyleButton.text
                                        font: formalStyleButton.font
                                        color: !formalStyleButton.enabled
                                               ? shell.muted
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
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.control
                                    onClicked: stylesModel.setPersonaCard(modelData.slug, "custom")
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
                                        radius: Corners.control
                                    }
                                    contentItem: Label {
                                        text: customStyleButton.text
                                        font: customStyleButton.font
                                        color: !customStyleButton.enabled
                                               ? shell.muted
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
                                color: shell.muted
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
                                        color: shell.muted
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
                    color: shell.muted
                    font.pixelSize: 13
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: styleRulesContent.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Corners.frame

                    ColumnLayout {
                        id: styleRulesContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 16
                        spacing: 10

                        Label {
                            text: qsTr("Rules apply to")
                            color: shell.muted
                            font.pixelSize: 12
                        }
                        ComboBox {
                            id: styleRuleScopeBox
                            objectName: "styleRuleScopeBox"
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            Accessible.name: qsTr("Rules apply to")
                            model: stylesPage.styleRuleScopeOptions()
                            textRole: "label"
                            valueRole: "value"
                            currentIndex: shell.indexOfValue(stylesPage.styleRuleScopeOptions(), stylesPage.ruleScope)
                            enabled: stylesModel.loaded && !stylesModel.loading
                            Material.roundedScale: Material.FullScale
                            background: Rectangle {
                                implicitWidth: 120
                                implicitHeight: parent.Material.textFieldHeight
                                color: theme.background
                                border.width: 1
                                border.color: parent.activeFocus
                                               ? theme.accent
                                               : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                radius: height / 2
                            }
                            onActivated: {
                                const options = stylesPage.styleRuleScopeOptions();
                                if (currentIndex < 0 || currentIndex >= options.length)
                                    return;
                                stylesPage.ruleScope = options[currentIndex].value;
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: stylesPage.ruleScopeOption.description || ""
                            color: shell.muted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        Label {
                            visible: stylesModel.loaded
                                     && (stylesPage.ruleScopeOption.rules || []).length === 0
                            Layout.fillWidth: true
                            text: qsTr("No writing rules yet")
                            color: shell.muted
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
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Material.FullScale
                                    onClicked: stylesModel.removeScopedRule(stylesPage.ruleScopeOption.scope,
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
                                enabled: stylesModel.loaded && !stylesModel.loading
                                Material.roundedScale: Corners.control
                                background: Rectangle {
                                    implicitWidth: 120
                                    implicitHeight: parent.Material.textFieldHeight
                                    color: theme.background
                                    border.width: 1
                                    border.color: parent.activeFocus
                                                   ? theme.accent
                                                   : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                    radius: Corners.control
                                }
                            }
                            PrimaryButton {
                                id: addStyleRuleButton
                                objectName: "addStyleRuleButton"
                                text: qsTr("Add rule")
                                enabled: stylesModel.loaded && !stylesModel.loading
                                         && styleRuleField.text.trim() !== ""
                                         && (stylesPage.ruleScopeOption.rules || []).length < 6
                                onClicked: {
                                    stylesPage.pendingRuleText = styleRuleField.text.trim();
                                    stylesPage.pendingRuleScope = stylesPage.ruleScope;
                                    stylesModel.addScopedRule(stylesPage.ruleScopeOption.scope,
                                                               stylesPage.ruleScopeOption.id || "",
                                                               styleRuleField.text);
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Up to 6 rules")
                            color: shell.muted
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
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: stylesPage.ruleScopeOption.scope === "app"
                                         && stylesPage.styleInheritedRules(stylesPage.ruleScopeOption.id || "").length === 0
                                Layout.fillWidth: true
                                text: qsTr("No inherited rules to toggle.")
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Repeater {
                                id: styleInheritedRulesRepeater
                                objectName: "styleInheritedRulesRepeater"
                                model: stylesPage.ruleScopeOption.scope === "app"
                                       ? stylesPage.styleInheritedRules(stylesPage.ruleScopeOption.id || "")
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
                                            color: shell.muted
                                            font.pixelSize: 11
                                        }
                                        Label {
                                            visible: modelData.excluded === true
                                            text: qsTr("Off in this app")
                                            color: shell.muted
                                            font.pixelSize: 11
                                        }
                                    }
                                    Switch {
                                        checked: !modelData.excluded
                                        Accessible.name: qsTr("Use %1 in this app").arg(modelData.text || "")
                                        enabled: stylesModel.loaded && !stylesModel.loading
                                        Material.roundedScale: Material.FullScale
                                        onToggled: stylesPage.setStyleInheritedRule(stylesPage.ruleScopeOption.id || "",
                                                                            modelData.id || "", checked)
                                    }
                                }
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Your apps")
                    color: shell.muted
                    font.pixelSize: 13
                }
                TextField {
                    id: styleAppSearchField
                    objectName: "styleAppSearchField"
                    Layout.fillWidth: true
                    Layout.maximumWidth: 420
                    placeholderText: qsTr("Search apps")
                    Accessible.name: qsTr("Search apps")
                    enabled: stylesModel.loaded
                    onTextChanged: stylesPage.styleAppQuery = text
                    Material.roundedScale: Material.FullScale
                    background: Rectangle {
                        implicitWidth: 120
                        implicitHeight: parent.Material.textFieldHeight
                        color: theme.background
                        border.width: 1
                        border.color: parent.activeFocus
                                       ? theme.accent
                                       : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                        radius: height / 2
                    }
                }
                Label {
                    visible: stylesModel.loaded && stylesPage.filteredStyleApps().length === 0
                    Layout.fillWidth: true
                    text: stylesPage.styleAppQuery.trim() !== "" ? qsTr("No apps match that search")
                                                           : qsTr("Your writing apps will appear here")
                    color: shell.muted
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                Repeater {
                    id: stylesAppsRepeater
                    objectName: "stylesAppsRepeater"
                    model: stylesPage.filteredStyleApps()
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: styleAppContent.implicitHeight + 24
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        radius: Corners.frame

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
                                        color: shell.muted
                                        elide: Text.ElideMiddle
                                        font.pixelSize: 11
                                    }
                                }
                                ComboBox {
                                    Layout.preferredWidth: 260
                                    Layout.fillWidth: styleAppRow.columns === 1
                                    Accessible.name: qsTr("Style for %1").arg(modelData.name || modelData.bundleId || "")
                                    model: stylesPage.stylePersonaOptions()
                                    textRole: "label"
                                    valueRole: "value"
                                    currentIndex: shell.indexOfValue(stylesPage.stylePersonaOptions(), modelData.personaSlug)
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    Material.roundedScale: Material.FullScale
                                    background: Rectangle {
                                        implicitWidth: 120
                                        implicitHeight: parent.Material.textFieldHeight
                                        color: theme.background
                                        border.width: 1
                                        border.color: parent.activeFocus
                                                       ? theme.accent
                                                       : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                        radius: height / 2
                                    }
                                    onActivated: {
                                        const options = stylesPage.stylePersonaOptions();
                                        if (currentIndex < 0 || currentIndex >= options.length)
                                            return;
                                        const chosen = options[currentIndex];
                                        if (chosen.value !== modelData.personaSlug)
                                            stylesModel.assignApp(modelData.bundleId || "", chosen.value,
                                                                   modelData.personaSlug || "");
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: qsTr("Tone")
                                    color: shell.muted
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
                                    model: stylesPage.styleAppToneOptions(modelData.personaCard || "standard")
                                    textRole: "label"
                                    valueRole: "value"
                                    currentIndex: shell.indexOfValue(stylesPage.styleAppToneOptions(modelData.personaCard || "standard"),
                                                                   modelData.overrideCard || "")
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    Material.roundedScale: Material.FullScale
                                    background: Rectangle {
                                        implicitWidth: 120
                                        implicitHeight: parent.Material.textFieldHeight
                                        color: theme.background
                                        border.width: 1
                                        border.color: parent.activeFocus
                                                       ? theme.accent
                                                       : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)
                                        radius: height / 2
                                    }
                                    onActivated: {
                                        const options = stylesPage.styleAppToneOptions(modelData.personaCard || "standard");
                                        if (currentIndex < 0 || currentIndex >= options.length)
                                            return;
                                        const chosen = options[currentIndex];
                                        const current = modelData.overrideCard || "";
                                        if (chosen.value === current)
                                            return;
                                        if (chosen.value === "")
                                            stylesModel.resetApp(modelData.bundleId || "");
                                        else
                                            stylesModel.setAppTone(modelData.bundleId || "",
                                                                    modelData.personaSlug || "global",
                                                                    chosen.value);
                                    }
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: stylesPage.styleAppOwnSummary(modelData)
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 11
                            }
                            Label {
                                visible: stylesModel.undoResetBundleId === modelData.bundleId
                                Layout.fillWidth: true
                                text: qsTr("%1 now uses %2 settings")
                                      .arg(modelData.name || modelData.bundleId || "")
                                      .arg(stylesPage.styleAppPersonaName(modelData))
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 11
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: modelData.hasOwnStyle === true
                                         || (stylesModel.undoResetBundleId === modelData.bundleId
                                             && stylesModel.undoResetAvailable)
                                Button {
                                    id: styleAppResetButton
                                    objectName: "styleAppResetButton"
                                    visible: modelData.hasOwnStyle === true
                                    text: qsTr("Reset")
                                    flat: true
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.small
                                    onClicked: stylesModel.resetApp(modelData.bundleId || "")
                                }
                                Button {
                                    id: styleAppUndoResetButton
                                    objectName: "styleAppUndoResetButton"
                                    visible: stylesModel.undoResetBundleId === modelData.bundleId
                                             && stylesModel.undoResetAvailable
                                    text: qsTr("Undo reset")
                                    flat: true
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.small
                                    onClicked: stylesModel.undoAppReset(modelData.bundleId || "")
                                }
                                Button {
                                    id: styleAppUseAcrossButton
                                    objectName: "styleAppUseAcrossButton"
                                    visible: modelData.hasOwnStyle === true
                                    text: qsTr("Use across %1")
                                          .arg(stylesPage.styleAppPersonaName(modelData))
                                    flat: true
                                    enabled: stylesModel.loaded && !stylesModel.loading
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Corners.control
                                    onClicked: stylesPage.confirmUseAcross(modelData)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
