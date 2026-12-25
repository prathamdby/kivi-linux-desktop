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
        anchors.rightMargin: 0
        spacing: 0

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
            Layout.leftMargin: 14
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 0

                Label {
                    objectName: "dictionaryRowTerm"
                    Layout.fillWidth: true
                    text: row && row.term ? row.term : ""
                    elide: Text.ElideRight
                    color: theme.foreground
                    font.pixelSize: 17
                    font.weight: Font.Medium
                }

                Row {
                    spacing: 0
                    Layout.alignment: Qt.AlignVCenter

                    Item {
                        visible: !!(row && row.learned === true)
                        width: 21.75
                        height: 15
                        Image {
                            objectName: "dictionaryLearnedMark"
                            x: 6
                            anchors.verticalCenter: parent.verticalCenter
                            source: "qrc:/brand/kivi-bird.png"
                            sourceSize.width: 16
                            sourceSize.height: 15
                            width: 15.75
                            height: 15
                            fillMode: Image.PreserveAspectFit
                            Accessible.name: "Learned by Kivi"
                            ToolTip.text: "Learned by Kivi"
                            ToolTip.visible: markHoverLearned.hovered
                            HoverHandler { id: markHoverLearned }
                        }
                    }

                    Item {
                        id: teamMark
                        objectName: "dictionaryTeamMark"
                        visible: !!(row && row.readOnly === true)
                        readonly property real lead: 5
                        readonly property real glyphSize: 17
                        readonly property real stroke: 1.8
                        property color ink: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                        property string pathData: "M9,5.6 A3,3 0 1 1 8.99,5.6 Z M3.4,19 C3.4,15.6 5.9,13.6 9,13.6 C12.1,13.6 14.6,15.6 14.6,19 Z M15.6,6.1 C16.9,6.4 17.9,7.5 17.9,8.8 C17.9,10.1 16.9,11.2 15.6,11.5 M17.2,13.9 C19.2,14.5 20.6,16.2 20.6,18.6"
                        width: lead + glyphSize
                        height: glyphSize
                        Accessible.name: "Team term"
                        Accessible.role: Accessible.Graphic
                        DictGlyph {
                            x: teamMark.lead
                            anchors.verticalCenter: parent.verticalCenter
                            size: teamMark.glyphSize
                            stroke: teamMark.stroke
                            ink: teamMark.ink
                            pathData: teamMark.pathData
                        }
                        ToolTip.text: "Team term"
                        ToolTip.visible: markHoverTeam.hovered
                        HoverHandler { id: markHoverTeam }
                    }

                    Item {
                        id: importedMark
                        objectName: "dictionaryImportedMark"
                        visible: !!(row && row.imported === true)
                        readonly property real lead: 5
                        readonly property real glyphSize: 17
                        readonly property real stroke: 1.8
                        property color ink: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                        property string pathData: "M4,13 L4,18.3 C4,19.5 5,20.5 6.2,20.5 L17.8,20.5 C19,20.5 20,19.5 20,18.3 L20,13 L15.4,13 C15.4,14.9 13.9,16.4 12,16.4 C10.1,16.4 8.6,14.9 8.6,13 Z M12,3.5 L12,10.8 M9,7.9 L12,10.9 L15,7.9"
                        width: lead + glyphSize
                        height: glyphSize
                        Accessible.name: "Imported from Wispr Flow"
                        Accessible.role: Accessible.Graphic
                        DictGlyph {
                            x: importedMark.lead
                            anchors.verticalCenter: parent.verticalCenter
                            size: importedMark.glyphSize
                            stroke: importedMark.stroke
                            ink: importedMark.ink
                            pathData: importedMark.pathData
                        }
                        ToolTip.text: "Imported from Wispr Flow"
                        ToolTip.visible: markHoverImported.hovered
                        HoverHandler { id: markHoverImported }
                    }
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

        Item {
            id: rowCue
            objectName: "dictionaryRowCue"
            implicitWidth: 26
            implicitHeight: 14
            Layout.preferredWidth: 26
            Layout.preferredHeight: 14
            Layout.alignment: Qt.AlignVCenter
            Layout.leftMargin: rowCue.lead
            Layout.rightMargin: rowCue.tail
            opacity: hover.hovered || rowRoot.selected ? 0.85 : 0.0
            activeFocusOnTab: false
            Accessible.ignored: true
            readonly property real glyphSize: 14
            readonly property real dotRadius: 1.6
            readonly property real lead: 6
            readonly property real tail: 12
            property color ink: rowRoot.categoryColor(rowRoot.leadCategory)

            DictGlyph {
                size: rowCue.glyphSize
                dots: true
                dotRadius: rowCue.dotRadius
                ink: rowCue.ink
            }
        }
    }
}
