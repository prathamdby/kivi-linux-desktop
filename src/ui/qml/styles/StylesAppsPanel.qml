import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import ".."

Item {
    id: root
    objectName: "stylesAppsPanel"
    implicitWidth: 460
    implicitHeight: 640

    property string voiceTitle: ""
    property bool voiceIsOther: false
    property bool hasGlobal: true
    property bool choosing: false
    property bool autoFill: true
    property var assignedApps: []
    property var availableApps: []

    readonly property int firstRows: 24
    readonly property int fillRows: 6
    readonly property int slideInMs: 350
    readonly property int slideOutMs: 300
    readonly property int fillIntervalMs: 16
    readonly property bool removeAvailable: !voiceIsOther && hasGlobal
    readonly property string queryTrimmed: searchField.text.trim()
    readonly property string onPcTitle: queryTrimmed.length === 0 ? "On this PC" : "Add from this PC"
    readonly property string chooseDialogTitle: "Add to " + voiceTitle
    readonly property string chooseDialogNameFilter: "Apps (*.desktop)"
    readonly property bool chooseDialogAcceptsExecutables: true
    readonly property bool showEmpty: queryTrimmed.length > 0 && inVoiceCount === 0 && onPcCount === 0
    readonly property bool filling: fillTimer.running

    property int builtCount: 0
    property int listedCount: 0
    property int inVoiceCount: 0
    property int onPcCount: 0
    property var builtAssignedRows: []
    property var builtAvailableRows: []
    property real slideOffset: 0
    property bool ready: false

    signal backRequested()
    signal doneRequested()
    signal openAppRequested(string bundleId)
    signal assignRequested(string bundleId, string name, string verb)
    signal chooseAppRequested()
    signal membershipErrorsCleared()
    signal slideOutFinished()

    Accessible.role: Accessible.Pane
    Accessible.name: "Apps"

    function nameMatches(name, query) {
        var q = String(query || "").trim()
        if (q.length === 0)
            return true
        return String(name || "").toLocaleLowerCase().indexOf(q.toLocaleLowerCase()) >= 0
    }

    function recount() {
        var q = searchField.text.trim()
        var assigned = root.assignedApps || []
        var available = root.availableApps || []
        var inCount = 0
        for (var i = 0; i < assigned.length; ++i) {
            if (nameMatches(assigned[i] && assigned[i].name, q))
                inCount++
        }
        var pcCount = 0
        for (var j = 0; j < available.length; ++j) {
            if (nameMatches(available[j] && available[j].name, q))
                pcCount++
        }
        inVoiceCount = inCount
        onPcCount = pcCount
        listedCount = assigned.length + available.length
    }

    function takeRows(list, count) {
        var out = []
        if (!list || count <= 0)
            return out
        var n = Math.min(list.length, count)
        for (var i = 0; i < n; ++i)
            out.push(list[i])
        return out
    }

    function refreshRows() {
        var assigned = root.assignedApps || []
        var available = root.availableApps || []
        builtAssignedRows = takeRows(assigned, builtCount)
        builtAvailableRows = takeRows(available, Math.max(0, builtCount - assigned.length))
    }

    function resetBuild() {
        if (!ready)
            return
        recount()
        var total = listedCount
        if (searchField.text.trim().length > 0)
            builtCount = total
        else
            builtCount = Math.min(total, firstRows)
        refreshRows()
    }

    function applyFilter() {
        if (!ready)
            return
        recount()
    }

    function fillBatch() {
        if (!ready)
            return
        var assigned = root.assignedApps || []
        var available = root.availableApps || []
        var total = assigned.length + available.length
        listedCount = total
        if (builtCount < total)
            builtCount = Math.min(total, builtCount + fillRows)
        refreshRows()
    }

    function slideIn() {
        slideOutAnim.stop()
        slideOffset = 460
        slideInAnim.start()
    }

    function slideOut() {
        slideInAnim.stop()
        slideOutAnim.from = slideOffset
        slideOutAnim.to = width > 0 ? width : 460
        slideOutAnim.start()
    }

    function settle() {
        slideInAnim.stop()
        slideOutAnim.stop()
        slideOffset = 0
    }

    function unload() {
        if (root.unloaded)
            return
        root.unloaded = true
        fillTimer.stop()
        membershipErrorsCleared()
    }

    property bool unloaded: false

    transform: Translate { x: root.slideOffset }

    NumberAnimation {
        id: slideInAnim
        target: root
        property: "slideOffset"
        to: 0
        duration: root.slideInMs
        easing.type: Easing.OutCubic
    }

    NumberAnimation {
        id: slideOutAnim
        target: root
        property: "slideOffset"
        duration: root.slideOutMs
        easing.type: Easing.OutCubic
        onFinished: root.slideOutFinished()
    }

    Timer {
        id: fillTimer
        interval: root.fillIntervalMs
        repeat: true
        running: root.ready && root.autoFill && root.builtCount < root.listedCount
        onTriggered: root.fillBatch()
    }

    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        onActivated: root.backRequested()
    }

    Component.onCompleted: {
        ready = true
        resetBuild()
        Qt.callLater(function() { searchField.forceActiveFocus() })
    }

    Component.onDestruction: unload()

    onAssignedAppsChanged: resetBuild()
    onAvailableAppsChanged: resetBuild()

    Rectangle {
        anchors.fill: parent
        color: theme.colors.surface1 || theme.background
    }

    Item {
        id: header
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 48

        Button {
            id: backButton
            objectName: "stylesAppsBack"
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            padding: 0
            leftPadding: 4
            rightPadding: 4
            implicitHeight: 22
            flat: true
            font.pixelSize: 13
            Accessible.name: "Back to " + root.voiceTitle
            Accessible.description: "esc"
            ToolTip.text: "Back"
            readonly property string backTooltipText: ToolTip.text
            ToolTip.visible: backHover.hovered
            ToolTip.delay: 400
            Material.roundedScale: theme.radius
            onClicked: root.backRequested()
            HoverHandler { id: backHover }
            contentItem: Row {
                spacing: 4
                Canvas {
                    width: 11
                    height: 11
                    anchors.verticalCenter: parent.verticalCenter
                    property color ink: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                    onInkChanged: requestPaint()
                    Component.onCompleted: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.save()
                        ctx.scale(width / 24, height / 24)
                        ctx.strokeStyle = ink
                        ctx.lineWidth = 2.3
                        ctx.lineJoin = "round"
                        ctx.lineCap = "round"
                        ctx.beginPath()
                        ctx.moveTo(14.5, 6.5)
                        ctx.lineTo(9, 12)
                        ctx.lineTo(14.5, 17.5)
                        ctx.stroke()
                        ctx.restore()
                    }
                }
                Label {
                    objectName: "stylesAppsBackLabel"
                    text: root.voiceTitle
                    color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            background: Rectangle { color: "transparent" }
        }

        Button {
            id: doneButton
            objectName: "stylesAppsDone"
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            implicitHeight: 28
            leftPadding: 12
            rightPadding: 12
            padding: 0
            text: "Done"
            font.pixelSize: 13
            font.weight: Font.Medium
            Accessible.name: "Done"
            Material.roundedScale: theme.radius
            onClicked: root.doneRequested()
            contentItem: Label {
                text: doneButton.text
                color: theme.foreground
                font.pixelSize: 13
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            background: Rectangle {
                radius: Math.min(8, Math.max(0, theme.radius))
                color: theme.colors.surface2 || theme.background
                border.width: 1
                border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
            }
        }

        Label {
            objectName: "stylesAppsTitle"
            anchors.centerIn: parent
            width: Math.max(40, parent.width - backButton.width - doneButton.width - 48)
            horizontalAlignment: Text.AlignHCenter
            text: "Apps"
            elide: Text.ElideRight
            color: theme.foreground
            font.pixelSize: 19
            font.weight: Font.DemiBold
            font.family: theme.displayFont
        }
    }

    TextField {
        id: searchField
        objectName: "stylesAppsSearch"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 8
        implicitHeight: 36
        placeholderText: length > 0 ? "" : "Search apps"
        placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
        color: theme.foreground
        selectByMouse: true
        leftPadding: 14
        rightPadding: 14
        font.pixelSize: 14
        Accessible.name: "Search apps"
        Material.roundedScale: theme.radius
        onTextChanged: root.applyFilter()
        background: Rectangle {
            radius: Math.min(18, Math.max(0, theme.radius))
            color: theme.colors.surface2 || theme.background
            border.width: 1
            border.color: searchField.activeFocus
                          ? theme.accent
                          : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
        }
    }

    Rectangle {
        id: hairline
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: searchField.bottom
        anchors.topMargin: 8
        height: 1
        color: theme.colors.hairline || theme.colors.border1 || theme.colors.selection
    }

    Flickable {
        id: listFlick
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: hairline.bottom
        anchors.bottom: parent.bottom
        contentWidth: width
        contentHeight: listColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        Column {
            id: listColumn
            width: listFlick.width
            spacing: 0

            Item {
                id: inVoiceHeader
                objectName: "stylesAppsInVoiceHeader"
                width: parent.width
                height: visible ? 28 : 0
                visible: root.inVoiceCount > 0

                Label {
                    objectName: "stylesAppsInVoiceTitle"
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "In " + root.voiceTitle
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                Label {
                    objectName: "stylesAppsInVoiceCount"
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: String(root.inVoiceCount)
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }

            Repeater {
                model: root.builtAssignedRows
                delegate: StylesAppPickerRow {
                    width: listColumn.width
                    bundleId: modelData.bundleId || ""
                    name: modelData.name || ""
                    caption: modelData.caption || ""
                    action: root.removeAvailable ? "Remove" : ""
                    actionGhost: root.removeAvailable
                    assigning: modelData.assigning === true
                    error: modelData.error || ""
                    iconSource: modelData.iconSource || ""
                    visible: root.nameMatches(modelData.name, root.queryTrimmed)
                    onActivated: root.openAppRequested(bundleId)
                    onActionTriggered: root.assignRequested(bundleId, name, "remove")
                }
            }

            Item {
                id: onPcHeader
                objectName: "stylesAppsOnPcHeader"
                width: parent.width
                height: visible ? 28 : 0
                visible: root.onPcCount > 0

                Label {
                    objectName: "stylesAppsOnPcTitle"
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.onPcTitle
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                Label {
                    objectName: "stylesAppsOnPcCount"
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: String(root.onPcCount)
                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }

            Repeater {
                model: root.builtAvailableRows
                delegate: StylesAppPickerRow {
                    width: listColumn.width
                    bundleId: modelData.bundleId || ""
                    name: modelData.name || ""
                    caption: modelData.ownerTitle ? ("In " + modelData.ownerTitle) : ""
                    action: modelData.ownerTitle ? "Move here" : "Add"
                    actionGhost: false
                    assigning: modelData.assigning === true
                    error: modelData.error || ""
                    iconSource: modelData.iconSource || ""
                    visible: root.nameMatches(modelData.name, root.queryTrimmed)
                    onActivated: root.assignRequested(bundleId, name, modelData.ownerTitle ? "move" : "add")
                    onActionTriggered: root.assignRequested(bundleId, name, modelData.ownerTitle ? "move" : "add")
                }
            }

            Button {
                id: chooseButton
                objectName: "stylesAppsChoose"
                width: parent.width
                implicitHeight: 36
                flat: true
                padding: 0
                enabled: !root.choosing
                text: "Choose another app\u2026"
                Accessible.name: "Choose another app\u2026"
                onClicked: {
                    if (!root.choosing)
                        root.chooseAppRequested()
                }
                contentItem: Row {
                    spacing: 10
                    leftPadding: 16
                    anchors.verticalCenter: parent.verticalCenter

                    Item {
                        width: 22
                        height: 13
                        anchors.verticalCenter: parent.verticalCenter
                        Canvas {
                            width: 13
                            height: 13
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            property color ink: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                            onInkChanged: requestPaint()
                            Component.onCompleted: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                ctx.save()
                                ctx.scale(width / 24, height / 24)
                                ctx.strokeStyle = ink
                                ctx.lineWidth = 1.9
                                ctx.lineJoin = "round"
                                ctx.lineCap = "round"
                                ctx.beginPath()
                                ctx.moveTo(7, 3.5)
                                ctx.lineTo(14, 3.5)
                                ctx.lineTo(18, 7.5)
                                ctx.lineTo(18, 20.5)
                                ctx.lineTo(7, 20.5)
                                ctx.closePath()
                                ctx.moveTo(14, 3.5)
                                ctx.lineTo(14, 7.5)
                                ctx.lineTo(18, 7.5)
                                ctx.stroke()
                                ctx.restore()
                            }
                        }
                    }

                    Label {
                        objectName: "stylesAppsChooseLabel"
                        text: "Choose another app\u2026"
                        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                        font.pixelSize: 15
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                background: Rectangle {
                    color: chooseHover.hovered
                           ? (theme.colors.sideRowHover || theme.colors.selection || theme.colors.surface2)
                           : "transparent"
                }
                HoverHandler { id: chooseHover }
            }

            Label {
                objectName: "stylesAppsEmpty"
                visible: root.showEmpty
                width: parent.width - 32
                x: 16
                topPadding: 10
                bottomPadding: 10
                wrapMode: Text.Wrap
                text: "No apps match \u201c" + root.queryTrimmed + "\u201d."
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 15
            }
        }
    }
}
