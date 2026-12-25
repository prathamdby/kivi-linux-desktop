import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: dictionaryPage
    objectName: "dictionaryPage"
    required property var shell

    property var dictionaryCategoryOptions: [
        { label: qsTr("People"), value: "people" },
        { label: qsTr("Entities"), value: "entities" },
        { label: qsTr("Slang & acronyms"), value: "slang_and_acronyms" },
        { label: qsTr("Technical terms"), value: "technical_terms" },
        { label: qsTr("Places"), value: "places" },
        { label: qsTr("Contact details"), value: "contact_details" },
        { label: qsTr("Other"), value: "other" }
    ]

    function confirmDelete(id) {
        shell.confirm({
            title: qsTr("Delete this word?"),
            body: qsTr("This removes the word and its taught pronunciations from your dictionary."),
            acceptLabel: qsTr("Delete word"),
            accept: function() {
                if (id === "")
                    return;
                if (dictionaryPage.editingId === id)
                    dictionaryPage.resetForm();
                dictionaryModel.deleteTerm(id);
            }
        });
    }

    function categoryLabel(value) {
        const index = shell.indexOfValue(dictionaryPage.dictionaryCategoryOptions, value);
        return dictionaryPage.dictionaryCategoryOptions[index].label;
    }

    property string editingId: ""
    property int pendingSave: -1
    property int pendingAlias: -1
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
                shell.indexOfValue(dictionaryPage.dictionaryCategoryOptions, "other");
        dictionaryAliasField.text = "";
        editingAliases = [];
        formError = "";
    }

    function beginEdit(item) {
        editingId = item.id || "";
        dictionaryWordField.text = item.canonicalWords || "";
        dictionaryNoteField.text = item.description || "";
        dictionaryCategoryBox.currentIndex =
                shell.indexOfValue(dictionaryPage.dictionaryCategoryOptions, item.category || "other");
        editingAliases = (item.wrongForms || []).slice();
        dictionaryAliasField.text = "";
        formError = "";
        dictionaryFlick.contentY = 0;
        dictionaryWordField.forceActiveFocus();
    }

    function syncAliases() {
        if (editingId === "")
            return;
        const terms = dictionaryModel.terms;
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
        const note = dictionaryNoteField.text.trim();
        const category = dictionaryPage.dictionaryCategoryOptions[dictionaryCategoryBox.currentIndex].value;
        if (editingId !== "")
            pendingSave = dictionaryModel.updateTerm(editingId, word, note, category);
        else
            pendingSave = dictionaryModel.createTerm(word, note, category,
                                                       dictionaryAliasField.text.trim());
    }

    function addAlias() {
        const form = dictionaryAliasField.text.trim();
        if (form.length === 0) {
            formError = qsTr("Add a wrong form first.");
            dictionaryAliasField.forceActiveFocus();
            return;
        }
        formError = "";
        pendingAlias = dictionaryModel.addAlias(editingId, form);
    }

    function removeAlias(aliasId) {
        pendingAlias = dictionaryModel.removeAlias(aliasId);
    }

    Connections {
        target: dictionaryModel
        function onRequestFinished(requestId, ok) {
            if (requestId === dictionaryPage.pendingAlias) {
                dictionaryPage.pendingAlias = -1;
                if (ok) {
                    dictionaryAliasField.text = "";
                    dictionaryPage.syncAliases();
                }
            }
            if (requestId === dictionaryPage.pendingSave) {
                dictionaryPage.pendingSave = -1;
                if (ok)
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
                color: shell.muted
                wrapMode: Text.Wrap
            }

            Rectangle {
                visible: !accountModel.signedIn
                Layout.fillWidth: true
                implicitHeight: signedOutDictionary.implicitHeight + 48
                color: theme.colors.surface1 || theme.background
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                radius: Corners.panel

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
                    visible: dictionaryModel.error !== ""
                    Layout.fillWidth: true
                    implicitHeight: dictionaryErrorRow.implicitHeight + 20
                    color: "transparent"
                    border.color: shell.danger
                    radius: Corners.row
                    RowLayout {
                        id: dictionaryErrorRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 10
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Memory request failed: %1").arg(dictionaryModel.error)
                            color: shell.danger
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                        }
                        Button {
                            text: qsTr("Reload")
                            flat: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: Material.FullScale
                            onClicked: dictionaryModel.refresh()
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: dictionaryFormColumn.implicitHeight + 32
                    color: theme.colors.surface1 || theme.background
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Corners.frame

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
                                enabled: !dictionaryModel.loading
                                Accessible.name: qsTr("Word or name")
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
                                enabled: !dictionaryModel.loading
                                Accessible.name: qsTr("Note (optional)")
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
                                model: dictionaryPage.dictionaryCategoryOptions
                                textRole: "label"
                                valueRole: "value"
                                enabled: !dictionaryModel.loading
                                Accessible.name: qsTr("Category")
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
                        }
                        Label {
                            visible: dictionaryPage.formError !== ""
                            Layout.fillWidth: true
                            text: dictionaryPage.formError
                            color: shell.danger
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
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: dictionaryPage.editingId !== ""
                                         && dictionaryPage.editingAliases.length === 0
                                text: qsTr("No wrong forms taught yet.")
                                color: shell.muted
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
                                        Material.roundedScale: Material.FullScale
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
                                    enabled: !dictionaryModel.loading
                                    Accessible.name: qsTr("A misheard form")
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
                                    onAccepted: dictionaryPage.editingId !== ""
                                                ? dictionaryPage.addAlias()
                                                : dictionaryPage.submitForm()
                                }
                                Button {
                                    objectName: "dictionaryAddAliasButton"
                                    visible: dictionaryPage.editingId !== ""
                                    text: qsTr("Add wrong form")
                                    enabled: !dictionaryModel.loading
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Material.FullScale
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
                                Material.roundedScale: Material.FullScale
                                onClicked: dictionaryPage.resetForm()
                            }
                            PrimaryButton {
                                id: dictionarySubmitButton
                                objectName: "dictionarySubmitButton"
                                text: dictionaryPage.editingId !== ""
                                      ? qsTr("Save changes")
                                      : qsTr("Add word")
                                enabled: !dictionaryModel.loading
                                onClicked: dictionaryPage.submitForm()
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("Your words")
                    color: shell.muted
                    font.pixelSize: 13
                }
                Label {
                    visible: dictionaryModel.loading && dictionaryModel.terms.length === 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Loading dictionary…")
                    color: shell.muted
                    font.pixelSize: 13
                }
                ColumnLayout {
                    visible: !dictionaryModel.loading && dictionaryModel.terms.length === 0
                             && dictionaryModel.error === ""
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
                        color: shell.muted
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                }
                Repeater {
                    model: dictionaryModel.terms
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: dictionaryCardColumn.implicitHeight + 32
                        color: theme.colors.surface1 || theme.background
                        border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                        radius: Corners.row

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
                                    Material.roundedScale: Corners.control
                                    onClicked: dictionaryPage.beginEdit(modelData)
                                }
                                Button {
                                    visible: !modelData.readOnly
                                    text: qsTr("Delete")
                                    flat: true
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: Material.FullScale
                                    onClicked: dictionaryPage.confirmDelete(modelData.id || "")
                                }
                            }
                            Label {
                                visible: (modelData.description || "") !== ""
                                         && modelData.description !== modelData.canonicalWords
                                Layout.fillWidth: true
                                text: modelData.description || ""
                                color: shell.muted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Label {
                                    text: dictionaryPage.categoryLabel(modelData.category || "other")
                                    color: shell.muted
                                    font.pixelSize: 11
                                }
                                Label {
                                    visible: modelData.usage > 0
                                    text: qsTr("Used %1 times").arg(modelData.usage || 0)
                                    color: shell.muted
                                    font.pixelSize: 11
                                }
                                Label {
                                    visible: modelData.readOnly === true
                                    text: qsTr("Shared")
                                    color: shell.muted
                                    font.pixelSize: 11
                                }
                                Item { Layout.fillWidth: true }
                            }
                            Label {
                                visible: (modelData.wrongForms || []).length > 0
                                Layout.fillWidth: true
                                text: qsTr("Also heard as: %1")
                                      .arg(dictionaryPage.wrongFormList(modelData.wrongForms || []))
                                color: shell.muted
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
