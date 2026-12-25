import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "."
import ".."

Item {
    id: root
    objectName: "Record.Recent"
    implicitWidth: 720
    implicitHeight: sectionVisible ? column.implicitHeight : 0
    visible: sectionVisible

    property var rows: []
    property bool retryable: false
    property int retryAllCount: 0
    property bool retryAllRunning: false
    property string retryAllBusyText: ""
    property int moreCount: 0
    property string moreLabel: ""
    property int moreBeforeIndex: -1
    property string selectedId: ""
    property string copiedId: ""
    property int copiedAckMs: 1400
    property bool textFocused: false
    property bool keysActive: true
    property int retrySummaryCount: 0
    property bool retriesOpen: false
    property bool offline: false
    property bool buttonFocused: false
    property string pendingFocusName: ""
    property int focusRestoreTries: 0
    property var shownBefore: []
    property var shownAfter: []

    readonly property bool sectionVisible: rows.length > 0 || retryable || retryAllCount > 0 || retryAllRunning || moreCount > 0 || retrySummaryCount > 0
    readonly property bool showRetryAll: !retryAllRunning && (retryable || retryAllCount > 0)
    readonly property string retryAllTip: retryAllCount === 1 ? "1 take to retry" : (retryAllCount + " takes to retry")
    readonly property string busyText: retryAllBusyText.length > 0 ? retryAllBusyText : "Retrying"
    readonly property bool keysReady: keysActive && visible && !textFocused && !textItemFocused
    readonly property bool canMoveSelection: keysReady && rows.length > 0
    readonly property bool canCopySelection: keysReady && copyTextOf(rowAt(selectedId)).length > 0
    readonly property bool canReturnSelection: canCopySelection && !buttonFocused
    readonly property bool canOpenSelection: keysReady && !buttonFocused && selectedId.length > 0 && !!rowAt(selectedId)
    property bool textItemFocused: false

    signal retryAllRequested()
    signal allTakesRequested()
    signal selectionMoved(string id)
    signal copySelectedRequested(string id, string text)
    signal openSelectedRequested(string id, string captureId)
    signal escapePressed()
    signal tabPressed()
    signal rowSelected(string id)
    signal copyRequested(string id, string text)
    signal openInHistoryRequested(string id, string captureId)
    signal retryRequested(string id)
    signal clearRequested(string id)
    signal moreInHistoryRequested()
    signal copiedAckExpired()
    signal retriesToggled()

    function focusIsText(item) {
        let node = item;
        while (node) {
            if (node instanceof TextField || node instanceof TextArea || node instanceof TextInput)
                return true;
            node = node.parent;
        }
        return false;
    }

    function focusIsButton(item) {
        let node = item;
        while (node) {
            if (node instanceof Button)
                return true;
            node = node.parent;
        }
        return false;
    }

    function syncFocusGuards() {
        const win = root.Window.window;
        const focus = win ? win.activeFocusItem : null;
        const text = !!(focus && focusIsText(focus));
        const button = !!(focus && focusIsButton(focus));
        if (text !== textItemFocused)
            textItemFocused = text;
        if (button !== buttonFocused)
            buttonFocused = button;
    }

    function textGuard() {
        syncFocusGuards();
        return textFocused || textItemFocused;
    }

    function rowAt(id) {
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i] && String(rows[i].id || "") === id)
                return rows[i];
        }
        return null;
    }

    function rowIds() {
        const ids = [];
        for (let i = 0; i < rows.length; ++i) {
            const id = rows[i] && rows[i].id ? String(rows[i].id) : "";
            if (id.length > 0)
                ids.push(id);
        }
        return ids;
    }

    function copyTextOf(row) {
        if (!row)
            return "";
        const text = row.kind === "unfinished" ? (row.savedText || row.copyText || "") : (row.copyText || "");
        return String(text).trim().length > 0 ? String(text) : "";
    }

    function selectRow(id) {
        selectedId = id || "";
        rowSelected(selectedId);
        selectionMoved(selectedId);
    }

    function handleKey(key, modifiers) {
        if (!sectionVisible || textGuard())
            return false;
        const mods = modifiers || 0;
        const ctrl = (mods & Qt.ControlModifier) !== 0;
        const plain = (mods & (Qt.ControlModifier | Qt.AltModifier | Qt.ShiftModifier | Qt.MetaModifier)) === 0;
        const ids = rowIds();
        let index = selectedId.length === 0 ? -1 : ids.indexOf(selectedId);
        if (key === Qt.Key_Down) {
            if (ids.length === 0 || ctrl)
                return false;
            selectRow(ids[Math.min(ids.length - 1, index + 1)]);
            return true;
        }
        if (key === Qt.Key_Up) {
            if (ids.length === 0 || ctrl)
                return false;
            const from = index >= 0 ? index : 0;
            selectRow(ids[Math.max(0, from - 1)]);
            return true;
        }
        if (key === Qt.Key_Return || key === Qt.Key_Enter) {
            if (!plain)
                return false;
            return copySelected();
        }
        if (key === Qt.Key_Space) {
            if (!plain)
                return false;
            const row = rowAt(selectedId);
            if (!row)
                return false;
            openSelectedRequested(selectedId, String(row.captureId || ""));
            openInHistoryRequested(selectedId, String(row.captureId || ""));
            return true;
        }
        if (key === Qt.Key_Escape) {
            if (selectedId.length === 0)
                return false;
            selectedId = "";
            escapePressed();
            selectionMoved("");
            return true;
        }
        if (key === Qt.Key_Tab) {
            selectedId = "";
            tabPressed();
            selectionMoved("");
            return false;
        }
        if (key === Qt.Key_C && mods === Qt.ControlModifier) {
            return copySelected();
        }
        return false;
    }

    function copySelected() {
        const row = rowAt(selectedId);
        const text = copyTextOf(row);
        if (!row || text.length === 0)
            return false;
        copySelectedRequested(selectedId, text);
        copyRequested(selectedId, text);
        return true;
    }

    function groupedCount(value) {
        const negative = value < 0;
        const digits = String(Math.abs(Math.trunc(value)));
        if (digits.length <= 3)
            return (negative ? "-" : "") + digits;
        const last = digits.slice(-3);
        let head = digits.slice(0, -3);
        let grouped = "";
        while (head.length > 2) {
            grouped = "," + head.slice(-2) + grouped;
            head = head.slice(0, -2);
        }
        return (negative ? "-" : "") + head + grouped + "," + last;
    }

    function summaryTitle() {
        const count = retrySummaryCount;
        return groupedCount(count) + (count === 1 ? " take to retry" : " takes to retry");
    }

    function summaryLine() {
        return offline ? "Retry when you\u2019re back online." : "Kivi kept what you said.";
    }

    function summaryToggleText() {
        if (!retriesOpen)
            return retrySummaryCount === 1 ? "View" : "View all";
        return "Hide";
    }

    function flipRetries() {
        retriesOpen = !retriesOpen;
        retriesToggled();
    }

    function findNamed(name) {
        function walk(item) {
            if (!item)
                return null;
            if (item.objectName === name)
                return item;
            const kids = item.children;
            for (let i = 0; i < kids.length; ++i) {
                const found = walk(kids[i]);
                if (found)
                    return found;
            }
            return null;
        }
        return walk(root);
    }

    function focusObjectName(item) {
        let node = item;
        while (node && node !== root) {
            const name = node.objectName ? String(node.objectName) : "";
            if (name.length > 0)
                return name;
            node = node.parent;
        }
        return "";
    }

    function rememberFocus() {
        const win = root.Window.window;
        const focus = win ? win.activeFocusItem : null;
        pendingFocusName = focus ? focusObjectName(focus) : "";
    }

    function canTakeFocus(item) {
        if (!item || !item.enabled)
            return false;
        let node = item;
        while (node) {
            if (!node.visible)
                return false;
            node = node.parent;
        }
        return true;
    }

    function restoreFocus() {
        if (pendingFocusName.length === 0)
            return;
        const item = findNamed(pendingFocusName);
        if (!item || !canTakeFocus(item)) {
            if (focusRestoreTries < 8) {
                focusRestoreTries += 1;
                Qt.callLater(restoreFocus);
            }
            return;
        }
        pendingFocusName = "";
        item.forceActiveFocus();
    }

    function publishRows() {
        rememberFocus();
        focusRestoreTries = 0;
        shownBefore = moreCount > 0 && moreBeforeIndex >= 0 ? sliceRows(0, moreBeforeIndex) : rows;
        shownAfter = moreCount > 0 && moreBeforeIndex >= 0 ? sliceRows(moreBeforeIndex, -1) : [];
        Qt.callLater(restoreFocus);
    }

    function markCopied(id) {
        copiedId = id || "";
        if (copiedId.length > 0)
            copyAck.restart();
    }

    function addArc(ctx, x1, y1, rx, ry, phiDeg, large, sweep, x2, y2) {
        if (rx === 0 || ry === 0) {
            ctx.lineTo(x2, y2);
            return;
        }
        const phi = phiDeg * Math.PI / 180;
        const sinPhi = Math.sin(phi);
        const cosPhi = Math.cos(phi);
        let rxAbs = Math.abs(rx);
        let ryAbs = Math.abs(ry);
        const dx = (x1 - x2) / 2;
        const dy = (y1 - y2) / 2;
        const x1p = cosPhi * dx + sinPhi * dy;
        const y1p = -sinPhi * dx + cosPhi * dy;
        const lambda = (x1p * x1p) / (rxAbs * rxAbs) + (y1p * y1p) / (ryAbs * ryAbs);
        if (lambda > 1) {
            const grown = Math.sqrt(lambda);
            rxAbs *= grown;
            ryAbs *= grown;
        }
        const sign = large === sweep ? -1 : 1;
        const num = rxAbs * rxAbs * ryAbs * ryAbs - rxAbs * rxAbs * y1p * y1p - ryAbs * ryAbs * x1p * x1p;
        const den = rxAbs * rxAbs * y1p * y1p + ryAbs * ryAbs * x1p * x1p;
        const coef = sign * Math.sqrt(Math.max(0, num / den));
        const cxp = coef * (rxAbs * y1p) / ryAbs;
        const cyp = coef * -(ryAbs * x1p) / rxAbs;
        const cx = cosPhi * cxp - sinPhi * cyp + (x1 + x2) / 2;
        const cy = sinPhi * cxp + cosPhi * cyp + (y1 + y2) / 2;
        function turn(ux, uy, vx, vy) {
            const dot = ux * vx + uy * vy;
            const len = Math.hypot(ux, uy) * Math.hypot(vx, vy) || 1;
            let angle = Math.acos(Math.max(-1, Math.min(1, dot / len)));
            if (ux * vy - uy * vx < 0)
                angle = -angle;
            return angle;
        }
        const theta1 = turn(1, 0, (x1p - cxp) / rxAbs, (y1p - cyp) / ryAbs);
        let delta = turn((x1p - cxp) / rxAbs, (y1p - cyp) / ryAbs, (-x1p - cxp) / rxAbs, (-y1p - cyp) / ryAbs);
        if (!sweep && delta > 0)
            delta -= Math.PI * 2;
        if (sweep && delta < 0)
            delta += Math.PI * 2;
        const steps = Math.max(8, Math.ceil(Math.abs(delta) / (Math.PI / 16)));
        for (let step = 1; step <= steps; ++step) {
            const t = theta1 + delta * (step / steps);
            const ex = rxAbs * Math.cos(t);
            const ey = ryAbs * Math.sin(t);
            ctx.lineTo(cx + cosPhi * ex - sinPhi * ey, cy + sinPhi * ex + cosPhi * ey);
        }
    }

    function paintRetryMark(ctx, size, ink) {
        const scale = size / 24;
        ctx.clearRect(0, 0, size, size);
        ctx.strokeStyle = ink;
        ctx.lineWidth = 1.53 * 1.05;
        ctx.lineCap = "round";
        ctx.lineJoin = "round";
        ctx.beginPath();
        ctx.moveTo(4 * scale, 12 * scale);
        addArc(ctx, 4 * scale, 12 * scale, 8 * scale, 8 * scale, 0, true, false, 6.5 * scale, 6.2 * scale);
        ctx.lineTo(4 * scale, 8.5 * scale);
        ctx.moveTo(4 * scale, 4 * scale);
        ctx.lineTo(4 * scale, 8.5 * scale);
        ctx.lineTo(8.5 * scale, 8.5 * scale);
        ctx.stroke();
    }

    function sliceRows(start, end) {
        const out = [];
        const last = end < 0 ? rows.length : Math.min(end, rows.length);
        for (let i = Math.max(0, start); i < last; ++i)
            out.push(rows[i]);
        return out;
    }

    onRowsChanged: publishRows()
    onMoreCountChanged: publishRows()
    onMoreBeforeIndexChanged: publishRows()
    Component.onCompleted: publishRows()

    onCopiedIdChanged: {
        if (copiedId.length > 0)
            copyAck.restart();
        else
            copyAck.stop();
    }

    Timer {
        id: copyAck
        interval: root.copiedAckMs
        onTriggered: {
            root.copiedId = "";
            root.copiedAckExpired();
        }
    }

    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() { root.syncFocusGuards() }
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
            root.handleKey(Qt.Key_Tab, event.modifiers);
            event.accepted = false;
            return;
        }
        event.accepted = root.handleKey(event.key, event.modifiers);
    }

    Shortcut {
        objectName: "recordKeyDown"
        sequences: ["Down"]
        context: Qt.WindowShortcut
        enabled: root.canMoveSelection
        onActivated: root.handleKey(Qt.Key_Down, Qt.NoModifier)
    }
    Shortcut {
        objectName: "recordKeyUp"
        sequences: ["Up"]
        context: Qt.WindowShortcut
        enabled: root.canMoveSelection
        onActivated: root.handleKey(Qt.Key_Up, Qt.NoModifier)
    }
    Shortcut {
        objectName: "recordKeyReturn"
        sequences: ["Return"]
        context: Qt.WindowShortcut
        enabled: root.canReturnSelection
        onActivated: root.handleKey(Qt.Key_Return, Qt.NoModifier)
    }
    Shortcut {
        objectName: "recordKeySpace"
        sequences: ["Space"]
        context: Qt.WindowShortcut
        enabled: root.canOpenSelection
        onActivated: root.handleKey(Qt.Key_Space, Qt.NoModifier)
    }
    Shortcut {
        objectName: "recordKeyEscape"
        sequences: ["Escape"]
        context: Qt.WindowShortcut
        enabled: root.keysReady && root.selectedId.length > 0
        onActivated: root.handleKey(Qt.Key_Escape, Qt.NoModifier)
    }
    Shortcut {
        objectName: "recordKeyCopy"
        sequences: ["Ctrl+C"]
        context: Qt.WindowShortcut
        enabled: root.canCopySelection
        onActivated: root.handleKey(Qt.Key_C, Qt.ControlModifier)
    }

    component RowSlot: Loader {
        required property var modelData
        width: parent ? parent.width : 0
        sourceComponent: modelData && modelData.kind === "unfinished" ? unfinishedRow : finishedRow
        onLoaded: {
            item.row = modelData;
            const id = String(modelData.id || "");
            item.copied = Qt.binding(function() { return root.copiedId === id; });
            item.selected = Qt.binding(function() { return root.selectedId === id; });
            if (modelData.kind === "unfinished")
                item.retryAllRunning = Qt.binding(function() { return root.retryAllRunning; });
            Qt.callLater(root.restoreFocus);
        }
    }

    component FinishedRowHost: RecordFinishedRow {
        property var row: ({})
        width: parent ? parent.width : implicitWidth
        rowId: String(row.id || "")
        appLabel: String(row.appLabel || "")
        iconSource: String(row.iconSource || "")
        preview: String(row.preview || "")
        ask: String(row.ask || "")
        timeLabel: String(row.timeLabel || "")
        timeTip: String(row.timeTip || "")
        retried: !!row.retried
        copyText: String(row.copyText || "")
        captureId: String(row.captureId || "")
        badgeKind: String(row.badgeKind || "")
        muted: !!row.muted
        onClicked: function(id) { root.selectRow(id); }
        onCopyRequested: function(id, text) { root.copyRequested(id, text); }
        onOpenInHistoryRequested: function(id, captureId) { root.openInHistoryRequested(id, captureId); }
    }

    component UnfinishedRowHost: RecordUnfinishedRow {
        property var row: ({})
        width: parent ? parent.width : implicitWidth
        rowId: String(row.id || "")
        appLabel: String(row.appLabel || "")
        iconSource: String(row.iconSource || "")
        title: String(row.title || "")
        line: String(row.line || "")
        timeLabel: String(row.timeLabel || "")
        savedText: String(row.savedText || row.copyText || "")
        captureId: String(row.captureId || "")
        chip: String(row.chip || "")
        busy: !!row.busy
        showRetry: row.showRetry !== false
        showClear: row.showClear !== false
        onClicked: function(id) { root.selectRow(id); }
        onCopyRequested: function(id, text) { root.copyRequested(id, text); }
        onOpenInHistoryRequested: function(id, captureId) { root.openInHistoryRequested(id, captureId); }
        onRetryRequested: function(id) { root.retryRequested(id); }
        onClearRequested: function(id) { root.clearRequested(id); }
    }

    Component { id: finishedRow; FinishedRowHost {} }
    Component { id: unfinishedRow; UnfinishedRowHost {} }

    Column {
        id: column
        width: parent.width
        spacing: 0
        visible: root.sectionVisible

        Item {
            width: parent.width
            height: 34

            Label {
                objectName: "recordRecentHeading"
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: "Recent"
                color: theme.foreground
                font.pixelSize: 14
                font.weight: Font.Medium
                Accessible.role: Accessible.Heading
                Accessible.name: "Recent"
            }

            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Row {
                    objectName: "Record.RetryAllBusy"
                    visible: root.retryAllRunning
                    height: 28
                    spacing: 0

                    BusyIndicator {
                        width: 14
                        height: 14
                        padding: 0
                        anchors.verticalCenter: parent.verticalCenter
                        running: root.retryAllRunning
                    }
                    Label {
                        objectName: "recordRetryAllBusyText"
                        anchors.verticalCenter: parent.verticalCenter
                        leftPadding: 8
                        rightPadding: 8
                        text: root.busyText
                        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                        font.pixelSize: 13
                    }
                }

                Button {
                    objectName: "Record.RetryAll"
                    visible: root.showRetryAll
                    height: 28
                    leftPadding: 10
                    rightPadding: 12
                    topPadding: 0
                    bottomPadding: 0
                    flat: true
                    focusPolicy: Qt.TabFocus
                    text: "Retry all"
                    Accessible.name: "Retry all"
                    Accessible.description: root.retryAllTip
                    ToolTip.text: root.retryAllTip
                    ToolTip.visible: retryAllHover.hovered
                    Material.roundedScale: theme.radius
                    contentItem: Label {
                        text: "\u21bb  Retry all"
                        color: theme.accentForeground || "#ffffff"
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(8, Math.max(0, theme.radius))
                        color: theme.accent || theme.colors.accent
                    }
                    HoverHandler { id: retryAllHover }
                    onClicked: root.retryAllRequested()
                }

                Button {
                    objectName: "Record.AllTakes"
                    height: 28
                    leftPadding: 10
                    rightPadding: 8
                    topPadding: 0
                    bottomPadding: 0
                    flat: true
                    focusPolicy: Qt.TabFocus
                    text: "All takes"
                    Accessible.name: "All takes"
                    Material.roundedScale: theme.radius
                    contentItem: Label {
                        text: "All takes  \u203a"
                        color: theme.foreground
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(8, Math.max(0, theme.radius))
                        color: allTakesHover.hovered ? (theme.colors.surface1 || theme.background) : "transparent"
                    }
                    HoverHandler { id: allTakesHover }
                    onClicked: root.allTakesRequested()
                }
            }
        }

        Rectangle {
            id: retrySummary
            objectName: "Record.RetrySummary"
            x: -10
            width: parent.width + 20
            visible: root.retrySummaryCount > 0
            height: visible ? summaryBody.implicitHeight + 20 : 0
            radius: 10
            color: Qt.rgba(summaryDanger.r, summaryDanger.g, summaryDanger.b, 15 / 255)
            implicitHeight: height
            Accessible.role: Accessible.StaticText
            Accessible.name: root.summaryTitle() + ". " + root.summaryLine()

            readonly property color summaryDanger: theme.colors.danger || theme.colors.red || theme.accent

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.flipRetries()
            }

            RowLayout {
                id: summaryBody
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 0

                Item {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 18
                    Layout.alignment: Qt.AlignVCenter

                    Canvas {
                        id: retryMark
                        objectName: "recordRetrySummaryMark"
                        width: 18
                        height: 18
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        onPaint: root.paintRetryMark(getContext("2d"), width, retrySummary.summaryDanger)
                        Component.onCompleted: requestPaint()
                        onWidthChanged: requestPaint()
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.flipRetries()
                    }
                }

                Item {
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 1
                }

                Column {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 0

                    Label {
                        objectName: "recordRetrySummaryTitle"
                        width: parent.width
                        text: root.summaryTitle()
                        color: theme.foreground
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        MouseArea {
                            anchors.fill: parent
                            onClicked: root.flipRetries()
                        }
                    }
                    Label {
                        objectName: "recordRetrySummaryLine"
                        width: parent.width
                        text: root.summaryLine()
                        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                        font.pixelSize: 13
                        topPadding: 2
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        MouseArea {
                            anchors.fill: parent
                            onClicked: root.flipRetries()
                        }
                    }
                }

                Button {
                    id: summaryToggle
                    objectName: "Record.RetrySummary.Toggle"
                    Layout.leftMargin: 14
                    Layout.alignment: Qt.AlignVCenter
                    height: 28
                    leftPadding: 10
                    rightPadding: 10
                    topPadding: 0
                    bottomPadding: 0
                    flat: true
                    focusPolicy: Qt.TabFocus
                    text: root.summaryToggleText()
                    Accessible.description: root.summaryTitle()
                    Material.roundedScale: theme.radius
                    contentItem: Label {
                        text: root.summaryToggleText()
                        color: toggleHover.hovered ? theme.foreground
                                                    : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: 6
                        color: toggleHover.hovered ? (theme.colors.surface1 || theme.background) : "transparent"
                    }
                    HoverHandler { id: toggleHover }
                    onClicked: root.flipRetries()
                    Keys.onReleased: function(event) {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !pressed) {
                            clicked();
                            event.accepted = true;
                        }
                    }
                }
            }



            onSummaryDangerChanged: retryMark.requestPaint()
        }

        Repeater {
            model: root.shownBefore
            delegate: RowSlot {
                width: column.width
            }
        }

        RecordRetryMoreButton {
            moreCount: root.moreCount
            label: root.moreLabel
            visible: root.moreCount > 0
            leftPadding: 32
            onMoreRequested: root.moreInHistoryRequested()
        }

        Repeater {
            model: root.shownAfter
            delegate: RowSlot {
                width: column.width
            }
        }
    }
}
