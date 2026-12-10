import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ToolButton {
    id: control
    property bool active: false
    property string symbol
    property string hint
    property bool emphasize: false

    implicitWidth: 34
    implicitHeight: 34
    padding: 0
    focusPolicy: Qt.NoFocus

    contentItem: Label {
        text: control.symbol
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: control.emphasize ? 15 : 14
        font.weight: control.emphasize ? Font.DemiBold : Font.Medium
        color: control.active ? theme.accentForeground : theme.foreground
    }

    background: Rectangle {
        radius: Math.min(8, theme.radius)
        color: control.active ? theme.accent
             : control.down ? theme.colors.selection
             : control.hovered ? (theme.light ? "#22000000" : "#22ffffff")
             : "transparent"
        border.color: control.active ? theme.accent : "transparent"
    }

    ToolTip.visible: hovered && hint.length > 0
    ToolTip.text: hint
    ToolTip.delay: 500
}
