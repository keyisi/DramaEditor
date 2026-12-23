import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control
    property string glyph
    property string hint
    property bool primary: false
    property bool soft: false
    property bool active: false
    property bool leading: false
    property int iconSize: 18
    property color ink: primary ? "#0b2725" : (active || hovered ? "#55ebd2" : "#e7e9ec")

    implicitWidth: Math.max(28, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(28, implicitContentHeight + 10)
    leftPadding: text.length ? 10 : 6
    rightPadding: leftPadding
    spacing: 7
    hoverEnabled: true
    opacity: enabled ? 1 : 0.4
    focusPolicy: Qt.TabFocus
    font.pixelSize: 13
    font.bold: primary
    Accessible.name: hint || text

    contentItem: Item {
        implicitHeight: Math.max(control.glyph ? control.iconSize : 0, label.implicitHeight)
        implicitWidth: (control.glyph ? control.iconSize : 0)
                     + (control.text && control.glyph ? control.spacing : 0) + label.implicitWidth
        Row {
            x: control.leading ? 0 : (parent.width - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            spacing: control.spacing
            Glyph {
                visible: control.glyph.length > 0
                anchors.verticalCenter: parent.verticalCenter
                name: control.glyph
                color: control.ink
                width: control.iconSize
                height: control.iconSize
            }
            Text {
                id: label
                visible: control.text.length > 0
                text: control.text
                textFormat: Text.PlainText
                color: control.ink
                font: control.font
                verticalAlignment: Text.AlignVCenter
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    background: Rectangle {
        radius: 5
        color: control.primary ? (control.down ? "#31c8b4" : control.hovered ? "#7df2de" : "#55ebd2")
              : control.down ? "#304441" : control.active ? "#20413e"
              : control.hovered ? "#31353c" : control.soft ? "#2d3036" : "transparent"
        border.color: control.visualFocus ? "#55ebd2" : "transparent"
    }
    ToolTip.text: hint
    ToolTip.delay: 550
    ToolTip.visible: hint.length > 0 && hovered
}
