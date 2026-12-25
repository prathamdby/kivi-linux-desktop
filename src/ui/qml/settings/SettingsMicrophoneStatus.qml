import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Whether the microphone can be used. Linux has no permission prompt, so this
// reports what the audio server says.
ColumnLayout {
    id: status

    // "checking", "granted", "missing", "unavailable", "muted", "busy" or "unknown"
    property string access: "checking"
    property bool canOpenSettings: true
    property bool openFailed: false
    signal openSettingsRequested()
    signal refreshRequested()

    readonly property var problems: ({
        missing: { reason: "No microphone found", tip: "No microphone is connected" },
        unavailable: { reason: "Selected mic unavailable",
                       tip: "Microphone is unavailable in your sound settings" },
        muted: { reason: "Microphone muted", tip: "Microphone is muted in your sound settings" },
        busy: { reason: "Microphone busy", tip: "Microphone is unavailable in your sound settings" },
        unknown: { reason: "Couldn't check microphones", tip: "Microphone access could not be checked" }
    })
    readonly property var problem: problems[access] || null

    spacing: 4
    Accessible.role: Accessible.StaticText
    Accessible.name: access === "granted" ? "Microphone access granted" : problem ? problem.tip : "checking…"

    Component.onCompleted: refreshRequested()

    Connections {
        target: status.Window.window
        function onActiveChanged() {
            if (status.Window.window.active)
                status.refreshRequested();
        }
    }

    Label {
        visible: status.access === "checking"
        Layout.alignment: Qt.AlignRight
        text: "checking…"
        color: theme.colors.inkTertiary
        font.pixelSize: 13
    }

    Row {
        objectName: "microphoneGranted"
        visible: status.access === "granted"
        Layout.alignment: Qt.AlignRight
        spacing: 5

        Canvas {
            anchors.verticalCenter: parent.verticalCenter
            width: 12
            height: 12
            property color ink: theme.colors.accentText
            onInkChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d");
                ctx.reset();
                ctx.strokeStyle = ink;
                ctx.lineWidth = 1.8;
                ctx.lineCap = "round";
                ctx.beginPath();
                ctx.moveTo(1, 6);
                ctx.lineTo(4.5, 9.5);
                ctx.lineTo(11, 2);
                ctx.stroke();
            }
        }
        Label {
            text: "Granted"
            color: theme.colors.accentText
            font.pixelSize: 13
        }
    }

    Label {
        objectName: "microphoneReason"
        visible: status.problem !== null
        Layout.alignment: Qt.AlignRight
        text: status.problem ? status.problem.reason : ""
        color: theme.colors.stateProcessing
        font.pixelSize: 13
    }
    SettingsButton {
        objectName: "Settings.Microphone.OpenPrivacySettings"
        visible: status.problem !== null && status.canOpenSettings
        Layout.alignment: Qt.AlignRight
        text: "Open settings…"
        Accessible.name: "Open microphone settings"
        ToolTip.visible: hovered
        ToolTip.text: status.problem ? status.problem.tip : ""
        onClicked: status.openSettingsRequested()
    }
    Label {
        objectName: "microphoneHint"
        visible: status.problem !== null && (!status.canOpenSettings || status.openFailed)
        Layout.alignment: Qt.AlignRight
        Layout.preferredWidth: 240
        Layout.maximumWidth: 240
        text: "Check your sound settings and input device."
        color: theme.colors.inkSecondary
        font.pixelSize: 12
        horizontalAlignment: Text.AlignRight
        wrapMode: Text.Wrap
    }
}
