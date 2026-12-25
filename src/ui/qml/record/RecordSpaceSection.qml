import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: section
    objectName: "Record.Space"
    implicitWidth: 800
    implicitHeight: heading.y + heading.height + 6 + cards.height

    property var space: ({})
    property bool reduceMotion: false
    readonly property int rowMinWidth: space && space.rowMinWidth ? space.rowMinWidth : 720
    readonly property bool wide: width <= 0 || width >= rowMinWidth
    readonly property var voiceState: space && space.voice ? space.voice : ({})
    readonly property var dictionaryState: space && space.dictionary ? space.dictionary : ({})
    readonly property var stylesState: space && space.styles ? space.styles : ({})

    signal cardClicked(string id)
    signal footClicked(string id)

    Label {
        id: heading
        objectName: "recordSpaceHeading"
        x: 0
        y: 28
        width: section.width
        height: 28
        verticalAlignment: Text.AlignVCenter
        text: (section.space && section.space.heading) || "Your space"
        color: theme.foreground
        font.pixelSize: 15
        font.weight: Font.DemiBold
        font.family: theme.displayFont
        elide: Text.ElideRight
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }

    Item {
        id: cards
        x: 0
        y: heading.y + heading.height + 6
        width: section.width
        readonly property real cardWidth: section.wide ? Math.max(0, (width - 20) / 3) : width
        readonly property real rowHeight: Math.max(voiceCard.implicitHeight, dictionaryCard.implicitHeight, stylesCard.implicitHeight)
        height: section.wide
                ? rowHeight
                : voiceCard.implicitHeight + dictionaryCard.implicitHeight + stylesCard.implicitHeight + 20

        RecordVoiceCard {
            id: voiceCard
            cardState: section.voiceState
            reduceMotion: section.reduceMotion
            width: cards.cardWidth
            height: section.wide ? cards.rowHeight : implicitHeight
            x: 0
            y: 0
            onClicked: section.cardClicked(cardState.id || "Record.Space.Voice")
            onFootClicked: section.footClicked(cardState.id || "Record.Space.Voice")
        }

        RecordDictionaryCard {
            id: dictionaryCard
            cardState: section.dictionaryState
            reduceMotion: section.reduceMotion
            width: cards.cardWidth
            height: section.wide ? cards.rowHeight : implicitHeight
            x: section.wide ? cards.cardWidth + 10 : 0
            y: section.wide ? 0 : voiceCard.height + 10
            onClicked: section.cardClicked(cardState.id || "Record.Space.Dictionary")
            onFootClicked: section.footClicked(cardState.id || "Record.Space.Dictionary")
        }

        RecordStylesCard {
            id: stylesCard
            cardState: section.stylesState
            reduceMotion: section.reduceMotion
            width: cards.cardWidth
            height: section.wide ? cards.rowHeight : implicitHeight
            x: section.wide ? (cards.cardWidth + 10) * 2 : 0
            y: section.wide ? 0 : dictionaryCard.y + dictionaryCard.height + 10
            onClicked: section.cardClicked(cardState.id || "Record.Space.Styles")
            onFootClicked: section.footClicked(cardState.id || "Record.Space.Styles")
        }
    }
}
