import QtQuick
import QtQuick.Controls
import ".."

// Shows a shortcut and records a new one: click, hold the keys, let go. The
// chord with the most keys held at once wins.
Item {
    id: field

    property string chord: ""
    // HotkeySettings, or anything with tokenForKey, compose, describe and assess.
    property var catalog: null
    property bool sentenceCase: false
    property bool reduceMotion: false
    readonly property bool capturing: _capturing
    readonly property string chordLabel: catalog && chord !== "" ? catalog.describe(chord) : ""
    readonly property string hint: copy(_capturing ? "press the keys you want"
                                        : chordLabel !== "" ? "click to change this shortcut"
                                                            : "click to set a shortcut")

    signal captureActiveChanged(bool active)
    signal chordCommitted(string chord)
    signal verdict(var verdict)

    property bool _capturing: false
    property var _held: []
    property var _peak: []

    implicitHeight: 28
    implicitWidth: Math.max(76, (keycap.visible ? keycap.implicitWidth + 12 : prompt.implicitWidth + 22))
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: _capturing ? copy("press keys") : chordLabel !== "" ? chordLabel : copy("click to set")
    Accessible.description: hint
    Accessible.onPressAction: toggle()

    function copy(text) {
        return sentenceCase ? text.charAt(0).toUpperCase() + text.slice(1) : text;
    }

    function arm() {
        if (_capturing)
            return;
        _held = [];
        _peak = [];
        _capturing = true;
        captureActiveChanged(true);
        forceActiveFocus();
    }

    function cancel() {
        if (!_capturing)
            return;
        _capturing = false;
        _held = [];
        _peak = [];
        captureActiveChanged(false);
    }

    function toggle() {
        if (_capturing)
            cancel();
        else
            arm();
    }

    // `id` identifies the physical key, so a release matches its press even
    // when a held modifier changes what the key reports.
    function keyDown(token, id) {
        const key = id || token;
        if (!_capturing || token === "" || _held.some(held => held.key === key))
            return;
        _held = _held.concat([{ key: key, token: token }]);
        if (_held.length >= _peak.length)
            _peak = _held.map(held => held.token);
        verdict(catalog.assess(catalog.compose(_peak)));
    }

    function keyUp(id) {
        if (!_capturing)
            return;
        _held = _held.filter(held => held.key !== id);
        if (_held.length === 0 && _peak.length > 0)
            commit();
    }

    function commit() {
        const next = catalog.compose(_peak);
        const result = catalog.assess(next);
        verdict(result);
        _held = [];
        _peak = [];
        if (result.risk === "blocked")
            return;
        _capturing = false;
        captureActiveChanged(false);
        chordCommitted(next);
    }

    onActiveFocusChanged: if (!activeFocus) cancel()
    onVisibleChanged: if (!visible) cancel()
    Component.onDestruction: cancel()

    Keys.onShortcutOverride: event => event.accepted = field.capturing
    Keys.onPressed: event => {
        if (!field.capturing) {
            if (!event.isAutoRepeat && (event.key === Qt.Key_Space || event.key === Qt.Key_Return
                                        || event.key === Qt.Key_Enter)) {
                field.arm();
                event.accepted = true;
            }
            return;
        }
        event.accepted = true;
        if (event.isAutoRepeat)
            return;
        if (event.key === Qt.Key_Escape) {
            field.cancel();
            return;
        }
        const token = field.catalog.tokenForKey(event.key, event.nativeScanCode);
        field.keyDown(token, event.nativeScanCode || token);
    }
    Keys.onReleased: event => {
        if (!field.capturing)
            return;
        event.accepted = true;
        if (!event.isAutoRepeat)
            field.keyUp(event.nativeScanCode || field.catalog.tokenForKey(event.key, event.nativeScanCode));
    }

    Rectangle {
        anchors.fill: parent
        radius: Math.min(8, theme.radius)
        color: field.capturing || hover.hovered ? theme.colors.accentWash
               : field.chordLabel !== "" ? "transparent" : theme.colors.surface1
    }

    Rectangle {
        id: outline
        objectName: "captureOutline"
        anchors.fill: parent
        radius: Math.min(8, theme.radius)
        color: "transparent"
        border.width: field.capturing || field.activeFocus ? 2 : 1
        border.color: field.capturing || field.activeFocus ? theme.accent
                      : hover.hovered ? theme.colors.inkSecondary
                      : field.chordLabel !== "" ? "transparent" : theme.colors.border1

        SequentialAnimation {
            id: pulse
            objectName: "capturePulse"
            running: field.capturing && field.visible && !field.reduceMotion
            loops: Animation.Infinite
            onRunningChanged: if (!running) outline.opacity = 1
            NumberAnimation { target: outline; property: "opacity"; to: 0.5; duration: 850; easing.type: Easing.InOutSine }
            NumberAnimation { target: outline; property: "opacity"; to: 1; duration: 850; easing.type: Easing.InOutSine }
        }
    }

    Keycap {
        id: keycap
        objectName: "captureKeycap"
        anchors.centerIn: parent
        visible: field.chordLabel !== "" && !field.capturing
        label: field.chordLabel
    }

    Label {
        id: prompt
        objectName: "capturePrompt"
        anchors.centerIn: parent
        visible: !keycap.visible
        text: field.copy(field.capturing ? "press keys" : "click to set")
        color: field.capturing ? theme.colors.accentText : theme.colors.inkTertiary
        font.pixelSize: 12
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler { onTapped: field.toggle() }

    ToolTip.visible: hover.hovered
    ToolTip.text: hint
    ToolTip.delay: 500
}
