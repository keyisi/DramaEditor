pragma ComponentBehavior: Bound

import QtQuick

Rectangle {
    id: curve
    required property string selectionId
    required property real shadows
    required property real midtones
    required property real lights
    signal adjusted(int point, real offset, bool finalChange)

    readonly property var offsets: [shadows, midtones, lights]
    property int point: 1
    implicitHeight: Math.round(Math.min(width * 0.72, 230))
    implicitWidth: 270
    radius: 5
    color: "#131519"
    border.color: activeFocus ? "#55ebd2" : "#373a40"
    activeFocusOnTab: true
    Accessible.name: "亮度曲线"
    Accessible.role: Accessible.Slider
    Accessible.description: "左右键选择控制点，上下键调整亮度，Home 复位"
    onOffsetsChanged: graph.requestPaint()
    onSelectionIdChanged: {
        drag.owner = ""
        point = 1
    }

    function bounded(offset) {
        return Math.round(Math.max(-40, Math.min(40, offset)))
    }

    Keys.onLeftPressed: point = Math.max(0, point - 1)
    Keys.onRightPressed: point = Math.min(2, point + 1)
    Keys.onUpPressed: adjusted(point, bounded(offsets[point] + 1), true)
    Keys.onDownPressed: adjusted(point, bounded(offsets[point] - 1), true)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) {
            adjusted(point, 0, true)
            event.accepted = true
        }
    }

    Canvas {
        id: graph
        anchors.fill: parent
        anchors.margins: 10

        function ypos(index) {
            const output = (index + 1) / 4 + curve.offsets[index] / 100
            return height * (1 - Math.max(0, Math.min(1, output)))
        }

        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.lineWidth = 1
            ctx.strokeStyle = "#31343a"
            ctx.beginPath()
            const step = width / 4
            for (let i = 0; i <= 4; i++) {
                ctx.moveTo(i * step, 0)
                ctx.lineTo(i * step, height)
                ctx.moveTo(0, i * height / 4)
                ctx.lineTo(width, i * height / 4)
            }
            ctx.stroke()
            ctx.strokeStyle = "#555960"
            ctx.beginPath()
            ctx.moveTo(0, height)
            ctx.lineTo(width, 0)
            ctx.stroke()

            const y = [height, ypos(0), ypos(1), ypos(2), 0]
            const slope = [y[1] - y[0], 0, 0, 0, y[4] - y[3]]
            for (let j = 1; j < 4; ++j) {
                const a = y[j] - y[j - 1]
                const b = y[j + 1] - y[j]
                if (a * b > 0)
                    slope[j] = 2 * a * b / (a + b)
            }
            ctx.beginPath()
            ctx.moveTo(0, height)
            for (let k = 0; k < 4; ++k)
                ctx.bezierCurveTo((k + 1 / 3) * step, y[k] + slope[k] / 3,
                                  (k + 2 / 3) * step, y[k + 1] - slope[k + 1] / 3,
                                  (k + 1) * step, y[k + 1])
            ctx.strokeStyle = "#55ebd2"
            ctx.lineWidth = 2
            ctx.stroke()
        }
        Repeater {
            model: 3
            delegate: Rectangle {
                required property int index
                x: (index + 1) * graph.width / 4 - radius
                y: graph.ypos(index) - radius
                width: curve.activeFocus && curve.point === index ? 12 : 9
                height: width
                radius: width / 2
                color: "#e8e9eb"
                border.width: 2
                border.color: "#55ebd2"
            }
        }
    }

    MouseArea {
        id: drag
        property string owner: ""
        anchors.fill: graph
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.SizeVerCursor
        preventStealing: true

        function moveTo(py, finalChange) {
            if (!owner || owner !== curve.selectionId || !enabled)
                return
            const offset = (1 - py / height) * 100 - (curve.point + 1) * 25
            curve.adjusted(curve.point, curve.bounded(offset), finalChange)
        }

        onPressed: mouse => {
            curve.forceActiveFocus(Qt.MouseFocusReason)
            curve.point = Math.max(0, Math.min(2, Math.round(mouse.x * 4 / width) - 1))
            if (mouse.button === Qt.RightButton) {
                curve.adjusted(curve.point, 0, true)
                return
            }
            owner = curve.selectionId
            moveTo(mouse.y, false)
        }
        onPositionChanged: mouse => {
            if (pressed)
                moveTo(mouse.y, false)
        }
        onReleased: mouse => {
            moveTo(mouse.y, true)
            owner = ""
        }
        onCanceled: {
            if (owner && owner === curve.selectionId && enabled)
                curve.adjusted(curve.point, curve.offsets[curve.point], true)
            owner = ""
        }
    }
}
