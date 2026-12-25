import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Windows Stats card (B5): 1:3 card, four slides, first-day state, dots and
// share pill. Official StatsArt-*.jpg art is not shipped yet; the gradient
// below is the themed fallback while artName() keeps the Windows resource
// names ready for drop-in.
Item {
    id: root
    objectName: "Record.Stats"

    property var slides: []
    property bool firstDay: false
    property string hotkey: ""
    property int currentIndex: 0
    property bool reduceMotion: false

    property bool _ready: false
    property string accessibleName: computeAccessibleName()

    signal shareRequested()
    signal howItWorks()

    readonly property int currentSlideIndex: slides.length > 0
                                              ? ((currentIndex % slides.length) + slides.length) % slides.length
                                              : 0
    readonly property var currentSlide: (slides.length > 0 && slides[currentSlideIndex])
                                        ? slides[currentSlideIndex]
                                        : ({
                                              kind: "today",
                                              label: "Words today",
                                              figure: "No words yet",
                                              unit: "",
                                              hasUnit: false,
                                              line: "today",
                                              hasLine: true,
                                              shareable: false,
                                              rawName: "today",
                                              artPaper: "StatsArt-paper-words-today.jpg",
                                              artNight: "StatsArt-night-words-today.jpg"
                                          })
    readonly property string slideKind: currentSlide.kind || "today"
    readonly property string figureText: firstDay ? "No words yet" : (currentSlide.figure || "")
    readonly property string unitText: (!firstDay && currentSlide.hasUnit === true && (currentSlide.unit || "").length > 0)
                                        ? String(currentSlide.unit) : ""
    readonly property bool hasUnit: unitText.length > 0
    readonly property string lineText: firstDay
                                       ? "Hold " + hotkey + " to dictate"
                                       : (currentSlide.line || "").toString()
    readonly property string slideLabel: currentSlide.label || "Words today"
    readonly property string artName: theme.light
                                      ? (currentSlide.artPaper || "StatsArt-paper-words-today.jpg")
                                      : (currentSlide.artNight || "StatsArt-night-words-today.jpg")
    readonly property color inkColor: theme.light ? "#254922" : "#FFF5DD"
    readonly property real cardHeight: cardFrame.height
    readonly property real layoutUnit: cardFrame.height / 325.0
    readonly property real columnFraction: slideKind === "topApp" ? 0.40
                                         : slideKind === "allTime" ? 0.335
                                         : 0.46
    readonly property real columnWidth: cardFrame.width * columnFraction
    readonly property int lineLines: slideKind === "allTime" ? 3 : 2
    readonly property int figureLines: slideKind === "topApp" ? 2 : 1
    readonly property real figureSmallest: slideKind === "topApp" ? 0.30 : 0.45
    readonly property bool showNav: !firstDay && slides.length > 0
    readonly property bool showNavControls: showNav && slides.length >= 2
    readonly property bool shareVisible: showNav && currentSlide.shareable === true
    readonly property string shareAccessibleName: "Share"
    readonly property string previousTooltip: "Previous"
    readonly property string nextTooltip: "Next"

    implicitWidth: 480
    implicitHeight: cardFrame.height + (showNav ? 44 : 0)

    function artNameFor(kind, night) {
        var artKind = "words-today";
        if (kind === "saved")
            artKind = "time-saved";
        else if (kind === "topApp")
            artKind = "top-app";
        else if (kind === "allTime")
            artKind = "all-time";
        return "StatsArt-" + (night ? "night" : "paper") + "-" + artKind + ".jpg";
    }

    function computeAccessibleName() {
        if (firstDay)
            return "No words yet. Hold " + hotkey + " to dictate";
        var slide = currentSlide;
        var head = slideLabel + ": " + (slide.figure || "");
        if (slide.unit && String(slide.unit).length > 0)
            head += " " + slide.unit;
        head = head.replace(/\s+$/, "");
        if (slide.line && String(slide.line).length > 0)
            head += ". " + slide.line;
        return head;
    }

    TextMetrics {
        id: unitMeasure
        font.family: theme.displayFont
        font.pixelSize: Math.max(1, 40 * root.layoutUnit)
        text: root.unitText
    }
    readonly property real unitWidth: hasUnit ? unitMeasure.advanceWidth : 0
    readonly property real figureRoom: Math.max(1, columnWidth - (hasUnit ? unitWidth + 10 * layoutUnit : 0))

    function fitsFigure(text, baseSize, room, lines, factor) {
        if (room <= 1)
            return false;
        var size = baseSize * factor;
        figureMeasure.font.family = theme.displayFont;
        figureMeasure.font.pixelSize = Math.max(1, size);
        var words = text.split(/\s+/);
        if (lines <= 1) {
            figureMeasure.text = text;
            return figureMeasure.advanceWidth <= room && figureMeasure.height <= baseSize * factor * 1.6;
        }
        var lineCount = 1;
        var current = "";
        for (var i = 0; i < words.length; ++i) {
            if (words[i].length === 0)
                continue;
            var candidate = current.length > 0 ? current + " " + words[i] : words[i];
            figureMeasure.text = candidate;
            if (figureMeasure.advanceWidth <= room) {
                current = candidate;
            } else {
                figureMeasure.text = words[i];
                if (figureMeasure.advanceWidth > room)
                    return false;
                ++lineCount;
                current = words[i];
                if (lineCount > lines)
                    return false;
            }
        }
        return lineCount <= lines
                && lineCount * figureMeasure.height <= baseSize * factor * 1.25 * lines + 1;
    }

    function computeFigureFontSize() {
        var baseSize = 100 * layoutUnit;
        var factor = 1.0;
        var room = figureRoom;
        var text = figureText;
        if (!text.length || room <= 1)
            return baseSize;
        for (; factor > figureSmallest; factor -= 0.025) {
            if (fitsFigure(text, baseSize, room, figureLines, factor))
                break;
        }
        return baseSize * Math.max(factor, figureSmallest);
    }

    TextMetrics {
        id: figureMeasure
        font.family: theme.displayFont
        text: ""
    }
    readonly property real figureFontSize: computeFigureFontSize()
    readonly property real unitFontSize: 40 * layoutUnit
    readonly property real lineFontSize: 18 * layoutUnit
    readonly property real lineMaxHeight: lineLines * 18 * layoutUnit * 1.3

    function goToSlide(n) {
        if (slides.length === 0)
            return;
        var wrapped = ((n % slides.length) + slides.length) % slides.length;
        if (wrapped === currentSlideIndex && currentIndex === wrapped)
            return;
        currentIndex = wrapped;
    }

    function playFade() {
        if (reduceMotion) {
            fadeAnim.stop();
            wordBlock.opacity = 1;
            return;
        }
        fadeAnim.stop();
        wordBlock.opacity = 0.35;
        fadeAnim.start();
    }

    Component.onCompleted: {
        _ready = true;
        wordBlock.opacity = 1;
    }
    onCurrentSlideIndexChanged: {
        if (_ready)
            playFade();
    }
    onReduceMotionChanged: {
        if (reduceMotion) {
            fadeAnim.stop();
            wordBlock.opacity = 1;
        }
    }

    Rectangle {
        id: cardFrame
        objectName: "Record.StatsCard"
        x: 0
        y: 0
        width: root.width
        height: width / 3.0
        radius: 18
        clip: true
        color: theme.light ? "#F6F1DE" : "#14261C"
        border.width: 1
        border.color: theme.colors.hairline || theme.colors.border1
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0.0; color: theme.light ? "#FBF6E4" : "#213E2E" }
            GradientStop { position: 1.0; color: theme.light ? "#E3E8CB" : "#0D1712" }
        }

        Rectangle {
            width: cardFrame.height * 0.9
            height: width
            radius: width / 2
            x: cardFrame.width - width * 0.62
            y: -height * 0.28
            color: Qt.rgba(root.inkColor.r, root.inkColor.g, root.inkColor.b, 0.055)
        }
        Rectangle {
            width: cardFrame.height * 0.55
            height: width
            radius: width / 2
            x: cardFrame.width * 0.56
            y: cardFrame.height * 0.56
            color: Qt.rgba(root.inkColor.r, root.inkColor.g, root.inkColor.b, 0.045)
        }

        Item {
            id: wordBlock
            x: 34 * root.layoutUnit
            width: root.columnWidth
            height: wordColumn.implicitHeight
            anchors.verticalCenter: parent.verticalCenter

            Column {
                id: wordColumn
                width: parent.width
                spacing: 0

                Item {
                    width: parent.width
                    height: Math.max(figureLabel.implicitHeight, root.hasUnit ? unitLabel.implicitHeight + 7 * root.layoutUnit : 0)

                    Text {
                        id: figureLabel
                        objectName: "Record.Stats.Figure"
                        x: 0
                        y: 0
                        text: root.figureText
                        color: root.inkColor
                        font.family: theme.displayFont
                        font.pixelSize: root.figureFontSize
                        font.weight: Font.DemiBold
                        wrapMode: root.figureLines > 1 ? Text.WordWrap : Text.NoWrap
                        maximumLineCount: root.figureLines
                        elide: Text.ElideRight
                        width: root.figureLines > 1 ? root.figureRoom : implicitWidth
                        lineHeightMode: Text.FixedHeight
                        lineHeight: root.figureFontSize * (root.figureLines > 1 ? 1.25 : 1.15)
                    }

                    Text {
                        id: unitLabel
                        objectName: "Record.Stats.Unit"
                        visible: root.hasUnit
                        x: figureLabel.width + 10 * root.layoutUnit
                        y: figureLabel.height - implicitHeight - 7 * root.layoutUnit
                        text: root.unitText
                        color: root.inkColor
                        font.family: theme.displayFont
                        font.pixelSize: root.unitFontSize
                        font.weight: Font.DemiBold
                    }
                }

                Item {
                    id: lineRow
                    width: parent.width
                    y: 2 * root.layoutUnit
                    height: Math.max(lineLabel.implicitHeight, howToButton.visible ? howToButton.height : 0)

                    Text {
                        id: lineLabel
                        objectName: "Record.Stats.Line"
                        width: howToButton.visible
                               ? Math.max(1, parent.width - howToButton.width - 12 * root.layoutUnit)
                               : parent.width
                        height: Math.min(implicitHeight, root.lineMaxHeight)
                        text: root.lineText
                        color: root.inkColor
                        font.pixelSize: root.lineFontSize
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        maximumLineCount: root.lineLines
                        elide: Text.ElideRight
                        lineHeight: 1.3
                        lineHeightMode: Text.ProportionalHeight
                        verticalAlignment: Text.AlignVCenter
                    }

                    RecordSmallButton {
                        id: howToButton
                        objectName: "Record.Stats.HowTo"
                        visible: root.firstDay
                        x: lineLabel.width + 12 * root.layoutUnit
                        anchors.verticalCenter: lineLabel.verticalCenter
                        text: "How it works"
                        accessibleName: "How it works"
                        overlay: true
                        onClicked: root.howItWorks()
                    }
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
        }
    }

    NumberAnimation {
        id: fadeAnim
        target: wordBlock
        property: "opacity"
        from: 0.35
        to: 1.0
        duration: 180
        easing.type: Easing.InOutQuad
    }

    Item {
        id: navItem
        objectName: "Record.StatsNav"
        visible: root.showNav
        x: 0
        y: cardFrame.height + 10
        width: root.width
        height: 34

        RowLayout {
            visible: root.showNavControls
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0

            Item {
                objectName: "Record.Stats.Previous"
                width: 28
                height: 28
                property string tooltipText: root.previousTooltip
                property string accessibleName: root.previousTooltip
                Accessible.role: Accessible.Button
                Accessible.name: accessibleName
                Accessible.onPressAction: root.goToSlide(root.currentSlideIndex - 1)
                Rectangle {
                    anchors.fill: parent
                    radius: 14
                    color: prevHover.hovered ? (theme.colors.surface2 || theme.colors.selection || theme.background) : "transparent"
                }
                RecordIcon {
                    anchors.centerIn: parent
                    name: "chevron-left"
                    size: 15
                    color: theme.colors.inkSecondary || theme.muted || theme.foreground
                }
                HoverHandler { id: prevHover; cursorShape: Qt.PointingHandCursor }
                MouseArea { anchors.fill: parent; onClicked: root.goToSlide(root.currentSlideIndex - 1) }
                ToolTip.text: tooltipText
                ToolTip.visible: prevHover.hovered
            }

            Row {
                id: dotsRow
                spacing: 0
                Repeater {
                    model: root.slides
                    delegate: Item {
                        required property int index
                        required property var modelData
                        objectName: "Record.Stats.Dot." + index
                        property bool active: index === root.currentSlideIndex
                        property int dotWidth: active ? 18 : 6
                        property string slideLabel: modelData.label || ""
                        property string itemStatus: (index + 1) + " of " + root.slides.length + (active ? ", selected" : "")
                        property string accessibleName: slideLabel
                        width: dotWidth + 6
                        height: 28
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: accessibleName
                        Accessible.description: itemStatus
                        Accessible.checked: active
                        Accessible.onPressAction: root.goToSlide(index)
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.dotWidth
                            height: 6
                            radius: 3
                            color: parent.active ? (theme.colors.foreground || theme.foreground)
                                                 : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                            opacity: parent.active ? 1.0 : 0.4
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.goToSlide(index)
                        }
                    }
                }
            }

            Item {
                objectName: "Record.Stats.Next"
                width: 28
                height: 28
                property string tooltipText: root.nextTooltip
                property string accessibleName: root.nextTooltip
                Accessible.role: Accessible.Button
                Accessible.name: accessibleName
                Accessible.onPressAction: root.goToSlide(root.currentSlideIndex + 1)
                Rectangle {
                    anchors.fill: parent
                    radius: 14
                    color: nextHover.hovered ? (theme.colors.surface2 || theme.colors.selection || theme.background) : "transparent"
                }
                RecordIcon {
                    anchors.centerIn: parent
                    name: "chevron-right"
                    size: 15
                    color: theme.colors.inkSecondary || theme.muted || theme.foreground
                }
                HoverHandler { id: nextHover; cursorShape: Qt.PointingHandCursor }
                MouseArea { anchors.fill: parent; onClicked: root.goToSlide(root.currentSlideIndex + 1) }
                ToolTip.text: tooltipText
                ToolTip.visible: nextHover.hovered
            }
        }

        Item {
            id: sharePill
            objectName: "Record.Stats.Share"
            visible: root.shareVisible
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: shareRow.implicitWidth + 26
            height: 34
            property string accessibleName: root.shareAccessibleName
            property string tooltipText: root.shareAccessibleName
            Accessible.role: Accessible.Button
            Accessible.name: accessibleName
            Accessible.onPressAction: root.shareRequested()
            Rectangle {
                anchors.fill: parent
                radius: 17
                color: theme.light ? (theme.colors.surface2 || "#FFFFFF")
                                   : (theme.colors.sideRowSelected || theme.colors.surface2 || "#202020")
                border.width: 1
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
            }
            RowLayout {
                id: shareRow
                anchors.centerIn: parent
                spacing: 0
                RecordIcon {
                    name: "share"
                    size: 16
                    color: theme.colors.foreground || theme.foreground
                }
                Text {
                    text: "Share"
                    color: theme.colors.foreground || theme.foreground
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 7
                }
            }
            HoverHandler { id: shareHover; cursorShape: Qt.PointingHandCursor }
            MouseArea { anchors.fill: parent; onClicked: root.shareRequested() }
        }
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: accessibleName
}
