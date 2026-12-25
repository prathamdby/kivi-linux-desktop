import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Rectangle {
    id: rowRoot
    objectName: "dictionaryRow"
    implicitHeight: 74
    implicitWidth: 560
    radius: Math.min(10, theme.radius)
    color: hover.hovered || selected
           ? Qt.rgba(categoryColor(row.leadCategory).r, categoryColor(row.leadCategory).g,
                     categoryColor(row.leadCategory).b, selected ? 0.16 : 0.08)
           : "transparent"
    border.width: 0

    property var row: ({})
    property bool selected: false
    property string rowId: row && row.id !== undefined ? row.id : ""
    readonly property string leadCategory: row && row.leadCategory ? row.leadCategory : "other"

    signal clicked(string id)

    function categoryColor(wire) {
        switch (wire) {
        case "people": return theme.colors.blue || theme.accent;
        case "entities": return theme.colors.magenta || theme.accent;
        case "slang_and_acronyms": return theme.colors.yellow || theme.accent;
        case "technical_terms": return theme.colors.cyan || theme.accent;
        case "places": return theme.colors.green || theme.accent;
        case "contact_details": return theme.colors.orange || theme.accent;
        default: return theme.colors.muted || theme.foreground;
        }
    }

    Accessible.role: Accessible.Button
    Accessible.name: row && row.spokenLabel ? row.spokenLabel : (row && row.term ? row.term : "")
    Accessible.description: row && row.helpText ? row.helpText : "Opens this term to edit"

    HoverHandler { id: hover }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: rowRoot.clicked(rowRoot.rowId)
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 14

        Item {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            Layout.alignment: Qt.AlignTop | Qt.AlignLeft
            Layout.topMargin: 18

            Rectangle {
                anchors.centerIn: parent
                width: 22
                height: 22
                radius: 7
                color: Qt.rgba(rowRoot.categoryColor(rowRoot.leadCategory).r,
                               rowRoot.categoryColor(rowRoot.leadCategory).g,
                               rowRoot.categoryColor(rowRoot.leadCategory).b, 0.18)
                border.color: rowRoot.categoryColor(rowRoot.leadCategory)
                border.width: 1
                Label {
                    anchors.centerIn: parent
                    text: row && row.leadLabel ? row.leadLabel.substring(0, 1) : "·"
                    color: rowRoot.categoryColor(rowRoot.leadCategory)
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.family: theme.displayFont
                }
            }
            ToolTip.text: row && row.categoriesTooltip ? row.categoriesTooltip : ""
            ToolTip.visible: hover.hovered
            ToolTip.delay: 500
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    objectName: "dictionaryRowTerm"
                    Layout.fillWidth: true
                    text: row && row.term ? row.term : ""
                    elide: Text.ElideRight
                    color: theme.foreground
                    font.pixelSize: 17
                    font.weight: Font.Medium
                }

                Image {
                    objectName: "dictionaryLearnedMark"
                    visible: !!(row && row.learned === true)
                    source: "qrc:/brand/kivi-bird.png"
                    sourceSize.width: 16
                    sourceSize.height: 15
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 15
                    Layout.alignment: Qt.AlignVCenter
                    fillMode: Image.PreserveAspectFit
                    Accessible.name: "Learned by Kivi"
                    ToolTip.text: "Learned by Kivi"
                    ToolTip.visible: markHoverLearned.hovered
                    HoverHandler { id: markHoverLearned }
                }

                Label {
                    objectName: "dictionaryTeamMark"
                    visible: !!(row && row.readOnly === true)
                    text: "◈"
                    color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                    font.pixelSize: 15
                    Layout.alignment: Qt.AlignVCenter
                    Accessible.name: "Team term"
                    ToolTip.text: "Team term"
                    ToolTip.visible: markHoverTeam.hovered
                    HoverHandler { id: markHoverTeam }
                }

                Label {
                    objectName: "dictionaryImportedMark"
                    visible: !!(row && row.imported === true)
                    text: "⇩"
                    color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                    font.pixelSize: 15
                    Layout.alignment: Qt.AlignVCenter
                    Accessible.name: "Imported from Wispr Flow"
                    ToolTip.text: "Imported from Wispr Flow"
                    ToolTip.visible: markHoverImported.hovered
                    HoverHandler { id: markHoverImported }
                }
            }

            Flow {
                objectName: "dictionaryRowForms"
                Layout.fillWidth: true
                visible: !!(row && row.chips && row.chips.length > 0)
                spacing: 6

                Repeater {
                    model: row && row.chips ? row.chips : []
                    delegate: Rectangle {
                        implicitWidth: chipLabel.implicitWidth + 20
                        implicitHeight: 24
                        radius: 12
                        color: theme.colors.surface2 || theme.colors.surface1 || theme.background
                        border.width: 1
                        border.color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
                        Label {
                            id: chipLabel
                            anchors.centerIn: parent
                            text: "“" + modelData + "”"
                            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                }
                Label {
                    objectName: "dictionaryRowFormsMore"
                    visible: row && row.overflow > 0
                    text: row && row.overflow > 0 ? "+" + row.overflow : ""
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        Label {
            objectName: "dictionaryRowCue"
            text: "›"
            color: rowRoot.categoryColor(rowRoot.leadCategory)
            opacity: hover.hovered || rowRoot.selected ? 0.85 : 0.0
            font.pixelSize: 18
            Layout.alignment: Qt.AlignVCenter
            Accessible.ignored: true
        }
    }
}
