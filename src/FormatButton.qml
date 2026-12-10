import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ToolButton {
    id: control
    property bool active: false
    property string symbol
    property string iconKind
    property string hint
    property bool emphasize: false

    implicitWidth: 34
    implicitHeight: 34
    padding: 0
    focusPolicy: Qt.NoFocus

    contentItem: Item {
        Label {
            anchors.fill: parent
            visible: control.iconKind.length === 0
            text: control.symbol
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: control.emphasize ? 15 : 14
            font.weight: control.emphasize ? Font.DemiBold : Font.Medium
            color: control.active ? theme.accentForeground : theme.foreground
        }

        Canvas {
            id: iconCanvas
            anchors.centerIn: parent
            width: 18
            height: 18
            visible: control.iconKind.length > 0
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                const ink = control.active ? theme.accentForeground : theme.foreground
                ctx.strokeStyle = ink
                ctx.fillStyle = ink
                ctx.lineWidth = 1.8
                ctx.lineCap = "round"

                function line(x, y, length) {
                    ctx.beginPath()
                    ctx.moveTo(x, y)
                    ctx.lineTo(x + length, y)
                    ctx.stroke()
                }
                function lines(widths, mode) {
                    for (let row = 0; row < widths.length; ++row) {
                        const y = 3.5 + row * 4
                        const w = widths[row]
                        const x = mode === "center" ? (18 - w) / 2 : mode === "right" ? 17 - w : 1
                        line(x, y, w)
                    }
                }

                if (control.iconKind === "align-left")
                    lines([16, 11, 15, 8], "left")
                else if (control.iconKind === "align-center")
                    lines([16, 11, 15, 8], "center")
                else if (control.iconKind === "align-right")
                    lines([16, 11, 15, 8], "right")
                else if (control.iconKind === "align-justify")
                    lines([16, 16, 16, 16], "left")
                else if (control.iconKind === "bullets" || control.iconKind === "numbering") {
                    for (let row = 0; row < 3; ++row) {
                        const y = 4 + row * 5
                        if (control.iconKind === "bullets") {
                            ctx.beginPath()
                            ctx.arc(2.4, y, 1.45, 0, Math.PI * 2)
                            ctx.fill()
                        } else {
                            ctx.font = "6px sans-serif"
                            ctx.fillText(String(row + 1), 0, y + 2)
                        }
                        line(6.5, y, 10.5)
                    }
                } else if (control.iconKind === "image") {
                    ctx.lineWidth = 1.5
                    ctx.strokeRect(1.5, 2.5, 15, 13)
                    ctx.beginPath()
                    ctx.arc(6, 6.4, 1.4, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.beginPath()
                    ctx.moveTo(3, 14.5)
                    ctx.lineTo(8, 9.5)
                    ctx.lineTo(11.5, 13)
                    ctx.lineTo(13.5, 10.8)
                    ctx.lineTo(16, 14.5)
                    ctx.closePath()
                    ctx.fill()
                }
            }
            onVisibleChanged: requestPaint()
            Component.onCompleted: requestPaint()
        }
    }

    onActiveChanged: iconCanvas.requestPaint()

    Connections {
        target: theme
        function onChanged() { iconCanvas.requestPaint() }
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
