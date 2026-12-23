import QtQuick

Item {
    id: wheel

    required property string label
    required property string selectionId
    required property real valueX
    required property real valueY
    property real em: 13
    signal adjusted(real dx, real dy, bool finalChange)

    implicitWidth: 90
    implicitHeight: width + Math.round(em * 1.95)
    activeFocusOnTab: true
    Accessible.name: label + "色轮"
    Accessible.role: Accessible.Slider
    Accessible.description: "方向键微调，Home 复位"
    onSelectionIdChanged: area.owner = ""

    function setPoint(dx, dy, finalChange) {
        const norm = Math.max(1, Math.sqrt(dx * dx + dy * dy))
        adjusted(dx / norm, dy / norm, finalChange)
    }

    Keys.onLeftPressed: setPoint(valueX - 0.02, valueY, true)
    Keys.onRightPressed: setPoint(valueX + 0.02, valueY, true)
    Keys.onUpPressed: setPoint(valueX, valueY - 0.02, true)
    Keys.onDownPressed: setPoint(valueX, valueY + 0.02, true)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) {
            adjusted(0, 0, true)
            event.accepted = true
        }
    }

    // The hue field is static. Moving the marker never repaints this canvas.
    Canvas {
        id: disc
        width: parent.width
        height: width
        readonly property real range: width * 0.43
        onPaint: {
            const ctx = getContext("2d")
            const r = width / 2
            if (r <= 0)
                return
            ctx.clearRect(0, 0, width, height)
            const hue = ctx.createConicalGradient(r, r, Math.PI / 2)
            const stops = ["#ff125d", "#eafe14", "#00fb69", "#00e9ff", "#3d27ff", "#e813fd", "#ff125d"]
            for (let i = 0; i < stops.length; ++i)
                hue.addColorStop(i / 6, stops[i])
            ctx.beginPath()
            ctx.arc(r, r, r, 0, 2 * Math.PI)
            ctx.fillStyle = hue
            ctx.fill()

            const shade = ctx.createRadialGradient(r, r, 0, r, r, 1.414 * range)
            shade.addColorStop(0.03, "#23252a")
            shade.addColorStop(1, "rgba(17,20,26,0.65)")
            ctx.beginPath()
            ctx.arc(r, r, range, 0, 2 * Math.PI)
            ctx.fillStyle = shade
            ctx.fill()
            ctx.strokeStyle = "rgba(255,255,255,0.33)"
            ctx.lineWidth = 1
            ctx.beginPath()
            ctx.moveTo(r - range, r)
            ctx.lineTo(r + range, r)
            ctx.moveTo(r, r - range)
            ctx.lineTo(r, r + range)
            ctx.stroke()
        }
    }

    Rectangle {
        width: Math.round(disc.width * 0.09)
        height: width
        radius: width / 2
        color: "#ffffff"
        x: disc.width / 2 + wheel.valueX * disc.range - radius
        y: disc.height / 2 + wheel.valueY * disc.range - radius
    }

    MouseArea {
        id: area
        property string owner: ""
        anchors.fill: disc
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        cursorShape: Qt.CrossCursor
        hoverEnabled: true

        function moveTo(px, py, finalChange) {
            if (owner && owner === wheel.selectionId && enabled)
                wheel.setPoint((px - width / 2) / disc.range, (py - height / 2) / disc.range, finalChange)
        }

        onPressed: mouse => {
            wheel.forceActiveFocus(Qt.MouseFocusReason)
            if (mouse.button === Qt.RightButton) {
                wheel.adjusted(0, 0, true)
                return
            }
            owner = wheel.selectionId
            moveTo(mouse.x, mouse.y, false)
        }
        onPositionChanged: mouse => {
            if (pressed)
                moveTo(mouse.x, mouse.y, false)
        }
        onReleased: mouse => {
            moveTo(mouse.x, mouse.y, true)
            owner = ""
        }
        onCanceled: {
            if (owner && owner === wheel.selectionId && enabled)
                wheel.adjusted(wheel.valueX, wheel.valueY, true)
            owner = ""
        }
    }

    Text {
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        font.pixelSize: Math.round(wheel.em * 0.9)
        text: wheel.label
        color: wheel.activeFocus || area.containsMouse ? "#55ebd2" : "#e8e9eb"
    }
}
