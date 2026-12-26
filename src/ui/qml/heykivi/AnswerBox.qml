import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import ".."
import "Corners.js" as Corners

// Kivi's box: the conversation or a kept result.
// It draws what `box` says and reports what the person asks for. Its window must
// take the keyboard while `typing` is true.
Rectangle {
    id: root

    property var box: ({})
    readonly property bool typing: editor.visible || (input !== null && input.activeFocus)
    property Item input: null
    property string draft: ""
    property string draftKey: ""
    property string focusedInputId: ""
    property bool editing: false
    property bool discardingEdit: false
    property bool copied: false
    property string openedLink: ""
    readonly property var sections: box.sections || []
    readonly property int count: box.count || 0
    readonly property int selected: box.selected || 0
    readonly property bool bigger: box.expanded === true
    readonly property string appName: box.appName || ""
    property bool pointerOver: false
    readonly property bool overHeaderButton: copyButton.hovered || expandButton.hovered || closeButton.hovered
    readonly property bool pageByArrow: visible && pointerOver && !overHeaderButton && count > 1
                                        && !typing && !editing

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent

    signal copyRequested(string text)
    signal eventSelected(int event)
    signal expandToggled()
    signal followUpRequested()
    signal answerSubmitted(string text)
    signal cancelRequested()
    signal undoRequested()
    signal copyOriginalRequested()
    signal textCommitted(string text)
    signal editRequested(string instruction)
    signal closeRequested()
    signal pointerChanged(bool hovered)

    implicitWidth: bigger ? 640 : 420
    implicitHeight: Math.min(bigger ? 760 : 440, column.implicitHeight + 24)
    visible: box.open === true
    color: theme.colors.surface1 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.accent
    radius: Corners.control

    function inputIdentity(rows) {
        const list = rows || sections;
        for (let i = 0; i < list.length; ++i) {
            if (list[i].role === "input")
                return list[i].id || "";
        }
        return "";
    }

    function submit() {
        if (draft.trim() === "")
            return;
        input.focus = false;
        answerSubmitted(draft);
    }

    function answerComposing() {
        return input !== null && input.inputMethodComposing;
    }

    function closeQuestion() {
        focusedInputId = "";
        input.focus = false;
        closeRequested();
    }

    function handleAnswerKey(key, modifiers, composing) {
        if (composing)
            return false;
        if (key === Qt.Key_Escape) {
            closeQuestion();
            return true;
        }
        if ((key === Qt.Key_Return || key === Qt.Key_Enter) && !(modifiers & Qt.ShiftModifier)) {
            submit();
            return true;
        }
        return false;
    }

    function commitEdit() {
        if (!editing || discardingEdit)
            return;
        const text = editor.text;
        const changed = text !== (box.editText || "");
        editing = false;
        if (changed)
            textCommitted(text);
    }

    function discardEdit() {
        discardingEdit = true;
        editing = false;
    }

    function startEdit() {
        if (count !== 0 || !box.editText || box.busy || box.kiviBusy)
            return;
        discardingEdit = false;
        editor.text = box.editText;
        editing = true;
        editor.forceActiveFocus();
    }

    function page(delta) {
        const next = selected + delta;
        if (next >= 0 && next < count)
            eventSelected(next);
    }

    function safeLink(raw) {
        if (!raw)
            return "";
        const value = String(raw).trim();
        const lower = value.toLowerCase();
        if (lower.indexOf("http://") === 0 || lower.indexOf("https://") === 0 || lower.indexOf("mailto:") === 0)
            return value;
        return "";
    }

    function escapeRich(value) {
        return value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
    }

    function keepLayout(value) {
        return escapeRich(value).replace(/ {2,}/g, match => "&nbsp;".repeat(match.length)).replace(/\n/g, "<br>");
    }

    function richAnswer(source) {
        if (!source)
            return "";
        const pattern = /\[([^\]]+)\]\(([^)]+)\)/g;
        let out = "";
        let last = 0;
        let found = false;
        let match = pattern.exec(source);
        while (match) {
            const safe = safeLink(String(match[2]).trim());
            out += keepLayout(source.slice(last, match.index));
            if (safe) {
                found = true;
                out += "<a href=\"" + escapeRich(safe) + "\">" + keepLayout(match[1]) + "</a>";
            } else {
                out += keepLayout(match[0]);
            }
            last = match.index + match[0].length;
            if (match[0].length === 0)
                pattern.lastIndex += 1;
            match = pattern.exec(source);
        }
        if (!found)
            return "";
        return out + keepLayout(source.slice(last));
    }

    function openLink(url) {
        const safe = safeLink(url);
        if (!safe)
            return;
        openedLink = safe;
        Qt.openUrlExternally(safe);
    }

    function offerCopySelection(textItem) {
        if (!textItem || textItem.selectedText === "" || count === 0)
            return;
        selectionMenu.selected = textItem.selectedText;
        const rect = textItem.cursorRectangle;
        const point = textItem.mapToItem(root, rect.x, rect.y + rect.height);
        selectionMenu.popup(root, point.x, point.y);
    }

    onCopyRequested: {
        copied = true;
        copyFlash.restart();
    }

    onBoxChanged: {
        if (input && input.activeFocus)
            focusedInputId = draftKey;
        const next = inputIdentity(box.sections || []);
        if (next !== draftKey) {
            draft = "";
            focusedInputId = "";
        }
        draftKey = next;
        if (!box.open) {
            discardingEdit = true;
            editing = false;
        }
    }

    onEditingChanged: {
        if (!editing)
            Qt.callLater(() => { if (!editing) discardingEdit = false; });
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible && !root.answerComposing() && (root.editing || root.input !== null)
        onActivated: {
            if (root.editing)
                root.discardEdit();
            else
                root.closeQuestion();
        }
    }

    Shortcut {
        sequence: "Left"
        enabled: root.pageByArrow
        onActivated: root.page(-1)
    }

    Shortcut {
        sequence: "Right"
        enabled: root.pageByArrow
        onActivated: root.page(1)
    }

    Timer {
        id: copyFlash
        interval: 1100
        onTriggered: root.copied = false
    }

    HoverHandler {
        onHoveredChanged: {
            root.pointerOver = hovered
            root.pointerChanged(hovered)
        }
    }

    Connections {
        target: root.Window.window
        function onActiveChanged() {
            const window = root.Window.window
            if (window && !window.active && root.editing && !root.discardingEdit)
                root.commitEdit()
        }
    }

    MouseArea {
        objectName: "editorBackdrop"
        anchors.fill: parent
        enabled: root.editing
        z: -1
        onClicked: root.commitEdit()
    }

    Menu {
        id: selectionMenu
        objectName: "selectionMenu"
        property string selected: ""
        padding: 4
        verticalPadding: 4
        Material.roundedScale: Corners.menu
        MenuItem {
            id: copySelection
            objectName: "copySelection"
            text: qsTr("Copy selection")
            onTriggered: root.copyRequested(selectionMenu.selected)
            background: Rectangle {
                implicitWidth: 200
                implicitHeight: copySelection.Material.menuItemHeight
                radius: Corners.menuRow
                color: copySelection.highlighted ? copySelection.Material.listHighlightColor : "transparent"
            }
        }
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            Label {
                objectName: "appName"
                visible: text !== ""
                text: root.appName
                elide: Text.ElideRight
                Layout.maximumWidth: 140
                font.pixelSize: 13
                font.weight: Font.Medium
                color: theme.foreground
            }
            BoxButton {
                objectName: "previousResult"
                cornerRadius: Corners.arrow
                visible: root.count > 1
                enabled: root.selected > 0
                text: "‹"
                hint: qsTr("previous result")
                description: qsTr("use left arrow and right arrow to browse")
                onClicked: root.eventSelected(root.selected - 1)
            }
            Repeater {
                model: root.count > 1 ? root.count : 0
                delegate: AbstractButton {
                    required property int index
                    objectName: "resultDot" + index
                    implicitWidth: 10
                    implicitHeight: 20
                    focusPolicy: Qt.NoFocus
                    Accessible.name: index === root.selected
                                     ? qsTr("result %1 of %2, selected").arg(index + 1).arg(root.count)
                                     : qsTr("result %1 of %2").arg(index + 1).arg(root.count)
                    Accessible.description: qsTr("use left arrow and right arrow to browse")
                    onClicked: root.eventSelected(index)
                    contentItem: Item {
                        Rectangle {
                            objectName: "resultMark"
                            anchors.centerIn: parent
                            width: 5
                            height: 5
                            radius: width / 2
                            color: index === root.selected ? theme.accent
                                   : (theme.colors.border2 || theme.colors.border1
                                      || theme.foreground)
                        }
                    }
                }
            }
            BoxButton {
                objectName: "nextResult"
                cornerRadius: Corners.arrow
                visible: root.count > 1
                enabled: root.selected < root.count - 1
                text: "›"
                hint: qsTr("next result")
                description: qsTr("use left arrow and right arrow to browse")
                onClicked: root.eventSelected(root.selected + 1)
            }
            Item { Layout.fillWidth: true }
            BoxButton {
                id: copyButton
                objectName: "copyButton"
                cornerRadius: height / 2
                visible: root.box.copyText ? true : false
                text: root.copied ? qsTr("Copied") : qsTr("Copy")
                onClicked: root.copyRequested(root.box.copyText)
            }
            BoxButton {
                id: expandButton
                objectName: "expandButton"
                implicitWidth: implicitHeight
                leftPadding: 0
                rightPadding: 0
                cornerRadius: height / 2
                visible: root.box.canExpand === true
                text: root.bigger ? "⤡" : "⤢"
                hint: root.bigger ? qsTr("show just this") : qsTr("show recent conversation")
                onClicked: root.expandToggled()
            }
            BoxButton {
                id: closeButton
                objectName: "closeButton"
                implicitWidth: implicitHeight
                leftPadding: 0
                rightPadding: 0
                cornerRadius: height / 2
                text: "✕"
                hint: qsTr("close")
                onClicked: root.closeRequested()
            }
        }

        Flickable {
            id: thread
            objectName: "thread"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: contentHeight
            visible: !root.editing
            clip: true
            contentWidth: width
            contentHeight: threadColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            property bool followBottom: true
            property bool pinning: false

            function nearBottom() {
                const maxY = Math.max(0, contentHeight - height);
                return maxY - contentY <= 18;
            }

            function pinToBottom() {
                if (!followBottom)
                    return;
                pinning = true;
                contentY = Math.max(0, contentHeight - height);
                pinning = false;
            }

            onContentYChanged: if (!pinning) followBottom = nearBottom()
            onContentHeightChanged: pinToBottom()
            onHeightChanged: pinToBottom()

            Column {
                id: threadColumn
                width: thread.width
                spacing: 8

                Repeater {
                    model: root.sections
                    delegate: Loader {
                        required property var modelData
                        width: threadColumn.width
                        sourceComponent: modelData.role === "button" ? buttonSection
                                         : modelData.role === "input" ? inputSection : textSection
                        onLoaded: item.section = modelData
                    }
                }
            }
        }

        MouseArea {
            objectName: "editorAway"
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            Layout.minimumHeight: 36
            visible: root.editing
            onClicked: root.commitEdit()
        }

        FocusScope {
            id: editorColumn
            Layout.fillWidth: true
            Layout.preferredHeight: editorLayout.implicitHeight
            visible: root.editing
            onActiveFocusChanged: {
                if (!activeFocus && root.editing && !root.discardingEdit)
                    root.commitEdit()
            }

            ColumnLayout {
                id: editorLayout
                width: parent.width
                spacing: 8

                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(220, editor.implicitHeight)
                    TextArea {
                        id: editor
                        objectName: "boxEditor"
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: root.bigger ? 17 : 15
                        color: theme.foreground
                        Keys.onPressed: event => {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                    && !(event.modifiers & Qt.ShiftModifier)) {
                                event.accepted = true;
                                root.commitEdit();
                            }
                        }
                        background: Rectangle {
                            implicitWidth: 120
                            implicitHeight: 40
                            radius: Corners.control
                            color: "transparent"
                            border.width: 1
                            border.color: editor.activeFocus ? theme.accent
                                          : (theme.colors.border1 || theme.colors.hairline || theme.foreground)
                        }
                    }
                }
                TextField {
                    id: instructionField
                    objectName: "instructionField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("ask kivi to edit — enter to send")
                    placeholderTextColor: theme.colors.inkTertiary || theme.foreground
                    Accessible.name: placeholderText
                    onAccepted: {
                        if (text.trim() === "")
                            return;
                        const instruction = text;
                        text = "";
                        root.discardEdit();
                        root.editRequested(instruction);
                    }
                    background: Rectangle {
                        implicitWidth: 120
                        implicitHeight: 40
                        radius: Corners.control
                        color: "transparent"
                        border.width: 1
                        border.color: instructionField.activeFocus ? theme.accent
                                      : (theme.colors.border1 || theme.colors.hairline || theme.foreground)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.box.banner ? true : false
            spacing: 8

            Label {
                objectName: "boxNote"
                Layout.fillWidth: true
                text: root.box.banner || ""
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: theme.colors.inkSecondary || theme.foreground
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.box.busy === true || root.box.followUp === true
            Item { Layout.fillWidth: true }
            BoxButton {
                objectName: "cancelButton"
                visible: root.box.busy === true
                text: "✕"
                hint: qsTr("cancel request")
                onClicked: root.cancelRequested()
            }
            BoxButton {
                objectName: "followUpButton"
                visible: root.box.followUp === true
                primary: true
                text: qsTr("Follow up")
                onClicked: {
                    if (root.draft.trim() !== "")
                        root.submit();
                    else
                        root.followUpRequested();
                }
            }
        }
    }

    Component {
        id: textSection

        Column {
            id: sectionColumn
            property var section: ({})
            readonly property string tooltip: section.tooltip || ""
            property bool tipShown: false
            readonly property bool quiet: ["instruction", "source", "receipt", "reason", "notice", "error", "reply"]
                                          .indexOf(section.role) >= 0
            spacing: 2
            objectName: "section-" + section.role

            TextEdit {
                id: body
                objectName: section.role === "answer" ? "answerText" : ""
                width: parent.width
                text: linked !== "" ? linked : (section.text || "")
                readonly property string linked: section.role === "answer" ? root.richAnswer(section.text || "") : ""
                textFormat: linked !== "" ? TextEdit.RichText : TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: true
                activeFocusOnPress: false
                font.family: theme.readingFont
                font.pixelSize: section.role === "receipt" ? 12 : root.bigger ? 17 : 15
                color: section.role === "error" ? (theme.colors.danger || theme.colors.error || theme.foreground)
                       : quiet ? (theme.colors.inkSecondary || theme.foreground) : theme.foreground
                selectionColor: theme.accent
                selectedTextColor: theme.accentForeground
                Accessible.description: section.tooltip || ""

                onLinkActivated: link => root.openLink(link)

                onSelectedTextChanged: {
                    if (root.count > 0 && selectedText !== "")
                        selectionOffer.restart();
                }

                Timer {
                    id: selectionOffer
                    interval: 80
                    onTriggered: root.offerCopySelection(body)
                }

                HoverHandler {
                    onHoveredChanged: sectionColumn.tipShown = hovered && (section.tooltip || "") !== ""
                }
                HintTip {
                    visible: sectionColumn.tipShown
                    text: section.tooltip || ""
                    cornerRadius: Corners.control
                }

                function copiesOnClick() {
                    return section.action === "copy" || (root.count === 0 && section.role === "answer");
                }

                function openLinkAt(point) {
                    if (textFormat !== TextEdit.RichText)
                        return false;
                    const safe = root.safeLink(linkAt(point.x, point.y));
                    if (!safe)
                        return false;
                    root.openLink(safe);
                    return true;
                }

                TapHandler {
                    enabled: section.role === "answer"
                    onTapped: (point, button) => {
                        if (button !== Qt.LeftButton || body.openLinkAt(point))
                            return;
                        if (tapCount === 1 && body.copiesOnClick())
                            root.copyRequested(section.text || "");
                    }
                    onDoubleTapped: root.startEdit()
                }
            }
            Label {
                objectName: "sectionDetail"
                width: parent.width
                visible: text !== ""
                text: section.detail || ""
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: theme.colors.inkTertiary || theme.foreground
            }
        }
    }

    Component {
        id: buttonSection

        Item {
            property var section: ({})
            implicitHeight: 26

            BoxButton {
                objectName: section.action === "copyOriginal" ? "copyOriginalButton" : "undoButton"
                enabled: section.action === "undo" || section.action === "copyOriginal"
                primary: true
                text: section.text || ""
                hint: section.detail || ""
                onClicked: {
                    if (section.action === "undo")
                        root.undoRequested();
                    else if (section.action === "copyOriginal")
                        root.copyOriginalRequested();
                }
            }
        }
    }

    Component {
        id: inputSection

        Column {
            id: inputColumn
            property var section: ({})
            spacing: 4
            onSectionChanged: answer.restoreFocus()

            RowLayout {
                width: parent.width
                spacing: 8

                TextArea {
                    id: answer
                    objectName: "answerField"
                    Layout.fillWidth: true
                    text: root.draft
                    enabled: section.action === "answer"
                    placeholderText: section.text || ""
                    placeholderTextColor: theme.colors.inkTertiary || theme.foreground
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: root.bigger ? 15 : 13
                    color: theme.foreground
                    Accessible.name: qsTr("Answer Kivi's clarification")
                    Accessible.description: qsTr("Enter sends. Shift Enter adds a line. Escape closes without sending.")
                    onTextChanged: {
                        if (length > 20000) {
                            const kept = cursorPosition;
                            text = text.slice(0, 20000);
                            cursorPosition = Math.min(kept, 20000);
                        }
                        root.draft = text;
                    }
                    Component.onCompleted: root.input = answer
                    Component.onDestruction: if (root.input === answer) root.input = null
                    onActiveFocusChanged: {
                        if (activeFocus)
                            root.focusedInputId = inputColumn.section.id || root.draftKey;
                    }
                    function restoreFocus() {
                        if (inputColumn.section.id && inputColumn.section.id === root.focusedInputId)
                            forceActiveFocus();
                    }
                    Keys.onPressed: event => {
                        if (root.handleAnswerKey(event.key, event.modifiers, inputMethodComposing))
                            event.accepted = true;
                    }
                    background: Rectangle {
                        implicitWidth: 120
                        implicitHeight: 40
                        radius: Corners.control
                        color: "transparent"
                        border.width: 1
                        border.color: answer.activeFocus ? theme.accent
                                      : (theme.colors.border1 || theme.colors.hairline || theme.foreground)
                    }
                }
                BoxButton {
                    objectName: "sendAnswerButton"
                    primary: true
                    enabled: section.action === "answer" && root.draft.trim() !== ""
                    text: "➤"
                    hint: qsTr("Send answer")
                    onClicked: root.submit()
                }
            }
            Label {
                objectName: "answerHint"
                width: parent.width
                text: section.detail || ""
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: theme.colors.inkTertiary || theme.foreground
            }
        }
    }
}
