import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: card
    objectName: "dictionaryReadOnlyCard"
    implicitWidth: 352
    implicitHeight: content.implicitHeight + 40
    radius: Math.min(16, Math.max(0, theme.radius))
    color: theme.colors.surface1 || theme.background
    border.width: 1
    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

    property var item: ({})
    property bool reduceMotion: false
    property bool present: true

    readonly property var categoryInfo: [
        { wire: "people", label: "People" },
        { wire: "entities", label: "Entities" },
        { wire: "slang_and_acronyms", label: "Shorthand & phrases" },
        { wire: "technical_terms", label: "Specialist terms" },
        { wire: "places", label: "Places" },
        { wire: "contact_details", label: "Contact details" },
        { wire: "other", label: "Other" }
    ]

    readonly property string term: item && item.term ? item.term : ""
    readonly property var forms: item && item.forms ? item.forms : []
    readonly property string note: item && item.note ? item.note : ""
    readonly property var categories: item && item.categories && item.categories.length > 0
                                      ? item.categories : ["other"]
    readonly property bool labelsEditable: item && item.labelsEditable !== undefined ? item.labelsEditable : true
    readonly property string heardPreview: forms.length > 0 ? forms[0] : (term.length > 0 ? term.toLowerCase() : "Aditya")
    readonly property string writtenPreview: term.length > 0 ? term : "Aaditya"

    signal closeRequested()

    function categoryLabel(wire) {
        for (let i = 0; i < categoryInfo.length; ++i) {
            if (categoryInfo[i].wire === wire)
                return categoryInfo[i].label;
        }
        return "Other";
    }

    ColumnLayout {
        id: content
        x: 20
        y: 20
        width: parent.width - 40
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                objectName: "dictionaryCardTitle"
                Layout.fillWidth: true
                text: "Team phrase"
                color: theme.foreground
                font.pixelSize: 20
                font.family: theme.displayFont
                elide: Text.ElideRight
            }

            Button {
                objectName: "dictionaryCardClose"
                implicitWidth: 32
                implicitHeight: 32
                flat: true
                text: "×"
                Accessible.name: "Close"
                ToolTip.text: "Close"
                ToolTip.visible: hoverClose.hovered
                Material.roundedScale: theme.radius
                HoverHandler { id: hoverClose }
                onClicked: card.closeRequested()
            }
        }

        Rectangle {
            objectName: "dictionaryCardNotice"
            Layout.fillWidth: true
            implicitHeight: noticeLabel.implicitHeight + 20
            radius: Math.min(10, theme.radius)
            color: theme.colors.surface2 || theme.background
            border.width: 1
            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection

            Label {
                id: noticeLabel
                objectName: "dictionaryCardNoticeText"
                anchors.fill: parent
                anchors.margins: 10
                text: "Your team shares this term. You can’t change it here."
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }

        Rectangle {
            objectName: "dictionaryCardPreview"
            Layout.fillWidth: true
            implicitHeight: previewColumn.implicitHeight + 28
            radius: Math.min(12, theme.radius)
            color: theme.colors.surface2 || theme.background
            border.width: 1
            border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
            Accessible.name: "Kivi writes " + card.writtenPreview + " instead of " + card.heardPreview

            ColumnLayout {
                id: previewColumn
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Image {
                        source: "qrc:/brand/kivi-bird.png"
                        sourceSize.width: 18
                        sourceSize.height: 17
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 17
                        fillMode: Image.PreserveAspectFit
                        Accessible.ignored: true
                    }
                    Label {
                        objectName: "dictionaryPreviewHeard"
                        Layout.fillWidth: true
                        text: card.heardPreview
                        color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                        font.pixelSize: 18
                        elide: Text.ElideRight
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        Layout.preferredWidth: 18
                        text: "→"
                        color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                        font.pixelSize: 16
                        horizontalAlignment: Text.AlignHCenter
                        Accessible.ignored: true
                    }
                    Label {
                        objectName: "dictionaryPreviewWritten"
                        Layout.fillWidth: true
                        text: card.writtenPreview
                        color: theme.foreground
                        font.pixelSize: 18
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: "Write it like this"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            TextField {
                objectName: "dictionaryTermField"
                Layout.fillWidth: true
                text: card.term
                readOnly: true
                focusPolicy: Qt.NoFocus
                enabled: false
                placeholderText: text.length > 0 ? "" : "e.g. Aaditya"
                Accessible.name: "Write it like this, required"
                Material.roundedScale: theme.radius
                font.pixelSize: 14
                opacity: 1.0
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: "Wrong forms"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Flow {
                objectName: "dictionaryCardsForms"
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: card.forms
                    delegate: Rectangle {
                        implicitWidth: formLabel.implicitWidth + 20
                        implicitHeight: 26
                        radius: 13
                        color: theme.colors.surface2 || theme.background
                        border.width: 1
                        border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
                        Label {
                            id: formLabel
                            anchors.centerIn: parent
                            text: "“" + modelData + "”"
                            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                            font.pixelSize: 12
                        }
                    }
                }

            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: "Description"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Rectangle {
                id: noteArea
                objectName: "dictionaryDescriptionField"
                property string text: card.note
                property string placeholderText: text.length > 0 ? "" : "e.g. my teammate"
                property real topPadding: 10
                property real leftPadding: 12
                Layout.fillWidth: true
                implicitHeight: Math.max(64, noteText.implicitHeight + topPadding + 10)
                radius: Math.min(8, theme.radius)
                color: theme.colors.surface2 || theme.background
                border.width: 1
                border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
                clip: true
                Accessible.role: Accessible.EditableText
                Accessible.name: "Description"
                Accessible.readOnly: true

                Label {
                    id: noteText
                    objectName: "dictionaryDescriptionText"
                    x: noteArea.leftPadding
                    y: noteArea.topPadding
                    width: parent.width - noteArea.leftPadding - 12
                    text: noteArea.text.length > 0 ? noteArea.text : noteArea.placeholderText
                    color: noteArea.text.length > 0
                           ? theme.foreground
                           : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            opacity: card.labelsEditable ? 1.0 : 0.5

            Label {
                text: "Categories"
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Flow {
                objectName: "dictionaryCardCategories"
                Layout.fillWidth: true
                spacing: 6
                enabled: false
                Repeater {
                    model: card.categoryInfo
                    delegate: Rectangle {
                        readonly property bool selected: card.categories.indexOf(modelData.wire) >= 0
                        implicitWidth: catLabel.implicitWidth + 20
                        implicitHeight: 28
                        radius: 14
                        color: selected ? (theme.colors.accentWash || theme.colors.surface2)
                                        : (theme.colors.surface2 || theme.background)
                        border.width: 1
                        border.color: selected ? theme.accent
                                               : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
                        Label {
                            id: catLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: selected ? (theme.colors.accentText || theme.foreground)
                                            : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                            font.pixelSize: 12
                        }
                    }
                }
            }
            Label {
                objectName: "dictionaryCategoriesUnavailable"
                Layout.fillWidth: true
                visible: !card.labelsEditable
                text: "Categories aren’t available right now."
                color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                objectName: "dictionaryCardCloseFooter"
                text: "Close"
                flat: true
                implicitHeight: 36
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                Accessible.name: "Close"
                onClicked: card.closeRequested()
            }
        }
    }
}
