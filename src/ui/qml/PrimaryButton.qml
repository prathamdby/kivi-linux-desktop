import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Filled call-to-action button. Styled explicitly so the fill and label
// contrast stay consistent across themes and offscreen captures.
Button {
    id: control

    implicitHeight: 40
    highlighted: true
    focusPolicy: Qt.NoFocus
    Material.roundedScale: theme.radius

    background: Rectangle {
        implicitWidth: 64
        implicitHeight: 40
        radius: Math.min(8, Math.max(0, theme.radius))
        color: !control.enabled
               ? (theme.colors.sideRowSelected || theme.colors.border1)
               : control.down ? Qt.darker(theme.accent, 1.15) : theme.accent
    }

    contentItem: Label {
        text: control.text
        textFormat: Text.PlainText
        font: control.font
        color: control.enabled
               ? (theme.accentForeground || theme.background)
               : (theme.colors.muted || theme.foreground)
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
