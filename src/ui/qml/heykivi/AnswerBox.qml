import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Kivi's box: the conversation or a kept result.
// It draws what `box` says and reports what the person asks for. Its window must
// take the keyboard while `typing` is true.
Rectangle {
    id: root

    property var box: ({})
    readonly property bool typing: editor.visible || (input !== null && input.activeFocus)
    property Item input: null
    property string draft: ""
    property bool editing: false
    readonly property var sections: box.sections || []
    readonly property int count: box.count || 0
    readonly property int selected: box.selected || 0
    readonly property bool bigger: box.expanded === true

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
    radius: Math.min(14, theme.radius)

    function submit() {
        if (draft.trim() !== "")
            answerSubmitted(draft);
    }

    function commitEdit() {
        if (!editing)
            return;
        editing = false;
        if (editor.text !== box.editText)
            textCommitted(editor.text);
    }

    function startEdit() {
        if (!box.editText || box.busy)
            return;
        editor.text = box.editText;
        editing = true;
        editor.forceActiveFocus();
    }

    onBoxChanged: {
        if (!sections.some(section => section.role === "input"))
            draft = "";
        if (!box.open)
            editing = false;
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible
        onActivated: {
            if (root.editing)
                root.editing = false;
            else
                root.closeRequested();
        }
    }

    HoverHandler {
        onHoveredChanged: root.pointerChanged(hovered)
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            visible: root.count > 1 || root.box.canExpand === true || root.box.copyText ? true : false

            BoxButton {
                objectName: "previousResult"
                visible: root.count > 1 && !root.bigger
                enabled: root.selected > 0
                text: "‹"
                hint: qsTr("previous result")
                onClicked: root.eventSelected(root.selected - 1)
            }
            Repeater {
                model: root.count > 1 && !root.bigger ? root.count : 0
                delegate: AbstractButton {
                    required property int index
                    objectName: "resultDot" + index
                    implicitWidth: 10
                    implicitHeight: 20
                    focusPolicy: Qt.NoFocus
                    Accessible.name: qsTr("result %1 of %2").arg(index + 1).arg(root.count)
                    onClicked: root.eventSelected(index)
                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent
                            width: 5
                            height: 5
                            radius: 3
                            color: index === root.selected ? theme.accent
                                                           : (theme.colors.border2 || theme.colors.border1 || theme.foreground)
                        }
                    }
                }
            }
            BoxButton {
                objectName: "nextResult"
                visible: root.count > 1 && !root.bigger
                enabled: root.selected < root.count - 1
                text: "›"
                hint: qsTr("next result")
                onClicked: root.eventSelected(root.selected + 1)
            }
            Item { Layout.fillWidth: true }
            BoxButton {
                objectName: "expandButton"
                visible: root.box.canExpand === true
                text: root.bigger ? "⤡" : "⤢"
                hint: root.bigger ? qsTr("show just this") : qsTr("show recent conversation")
                onClicked: root.expandToggled()
            }
            BoxButton {
                objectName: "copyButton"
                visible: root.box.copyText ? true : false
                text: "⧉"
                hint: qsTr("Copy selected Kivi output")
                onClicked: root.copyRequested(root.box.copyText)
            }
        }

        Flickable {
            id: thread
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: contentHeight
            visible: !root.editing
            clip: true
            contentWidth: width
            contentHeight: threadColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            onContentHeightChanged: contentY = Math.max(0, contentHeight - height)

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

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.editing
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
                    Accessible.name: qsTr("Edit Kivi's text")
                    Keys.onPressed: event => {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && !(event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true;
                            root.commitEdit();
                        }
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
                    root.commitEdit();
                    root.editRequested(instruction);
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
            property var section: ({})
            readonly property bool quiet: ["instruction", "source", "receipt", "reason", "notice", "error", "reply"]
                                          .indexOf(section.role) >= 0
            spacing: 2
            objectName: "section-" + section.role

            TextEdit {
                width: parent.width
                text: section.text || ""
                textFormat: TextEdit.PlainText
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

                TapHandler {
                    enabled: section.role === "answer"
                    onTapped: (point, button) => {
                        if (tapCount === 1)
                            root.copyRequested(section.text);
                    }
                    onDoubleTapped: root.startEdit()
                }
            }
            Label {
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
                objectName: section.action === "undo" ? "undoButton" : "copyOriginalButton"
                primary: true
                text: section.text || ""
                hint: section.detail || ""
                onClicked: {
                    if (section.action === "undo")
                        root.undoRequested();
                    else
                        root.copyOriginalRequested();
                }
            }
        }
    }

    Component {
        id: inputSection

        Column {
            property var section: ({})
            spacing: 4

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
                    onTextChanged: root.draft = text
                    Component.onCompleted: root.input = answer
                    Component.onDestruction: if (root.input === answer) root.input = null
                    Keys.onPressed: event => {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && !(event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true;
                            root.submit();
                        }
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
                width: parent.width
                text: section.detail || ""
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: theme.colors.inkTertiary || theme.foreground
            }
        }
    }
}
