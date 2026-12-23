import QtQuick

Item {
    id: control

    required property string label
    required property string setting
    required property string selectionId
    required property real value
    property real minimum: -100
    property real maximum: 100
    property real initial: 0
    property int decimals: 0
    property string suffix: ""
    property real em: 13
    property color fromColor: "#777777"
    property color toColor: "#eeeeee"
    signal adjusted(real amount, bool finalChange)

    readonly property real gap: em * (width < 255 ? 0.55 : 0.65)
    readonly property real stepSize: Math.pow(10, -decimals)
    readonly property real buttonWidth: Math.max(8, Math.min(12, em * 0.72))
    readonly property real displayed: drag.owner !== "" ? drag.amount : value
    readonly property string formatted: (minimum < 0 && displayed > 0 ? "+" : "")
                                         + displayed.toFixed(decimals) + suffix
    implicitHeight: Math.round(2.06 * em)
    implicitWidth: 260
    objectName: "slider_" + setting
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: label
    Accessible.description: formatted
    Accessible.onIncreaseAction: adjustBy(stepSize)
    Accessible.onDecreaseAction: adjustBy(-stepSize)

    function normalized(amount) {
        const bounded = Math.max(minimum, Math.min(maximum, amount))
        return Number(bounded.toFixed(decimals))
    }

    function adjustBy(delta) {
        const next = normalized(value + delta)
        if (enabled && next !== value)
            adjusted(next, true)
    }

    onSelectionIdChanged: {
        drag.owner = ""
        entry.owner = ""
        entry.focus = false
    }
    Keys.onLeftPressed: event => adjustBy(-stepSize * (event.modifiers & Qt.ShiftModifier ? 10 : 1))
    Keys.onRightPressed: event => adjustBy(stepSize * (event.modifiers & Qt.ShiftModifier ? 10 : 1))
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            adjusted(event.key === Qt.Key_Home ? minimum : maximum, true)
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            entry.forceActiveFocus(Qt.TabFocusReason)
            event.accepted = true
        }
    }

    Text {
        width: 4 * control.em
        anchors.verticalCenter: parent.verticalCenter
        text: control.label
        color: "#e8e9eb"
        font.pixelSize: control.em
    }

    MouseArea {
        id: drag
        property string owner: ""
        property real amount: 0
        x: 4 * control.em + control.gap
        width: Math.max(1, box.x - x - control.gap)
        height: parent.height
        preventStealing: true
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor

        function moveTo(px, finalChange) {
            if (!owner || owner !== control.selectionId || !enabled)
                return
            const ratio = Math.max(0, Math.min(1, px / width))
            amount = control.normalized(control.minimum + ratio * (control.maximum - control.minimum))
            control.adjusted(amount, finalChange)
        }

        onPressed: mouse => {
            control.forceActiveFocus(Qt.MouseFocusReason)
            if (mouse.button === Qt.RightButton) {
                control.adjusted(control.initial, true)
                return
            }
            owner = control.selectionId
            moveTo(mouse.x, false)
        }
        onPositionChanged: mouse => {
            if (pressed)
                moveTo(mouse.x, false)
        }
        onReleased: mouse => {
            moveTo(mouse.x, true)
            owner = ""
        }
        onCanceled: {
            if (owner && owner === control.selectionId && enabled)
                control.adjusted(amount, true)
            owner = ""
        }

        Rectangle {
            width: parent.width
            height: 4
            radius: 2
            anchors.verticalCenter: parent.verticalCenter
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: control.fromColor }
                GradientStop { position: 1; color: control.toColor }
            }
        }
        Rectangle {
            x: (control.displayed - control.minimum) / (control.maximum - control.minimum)
               * parent.width - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(control.em * (drag.containsMouse || drag.pressed ? 1.05 : 0.9))
            height: width
            radius: width / 2
            color: "#eeeeee"
            border.width: control.activeFocus ? 2 : 0
            border.color: "#55ebd2"
        }
    }

    Rectangle {
        id: box
        width: Math.round(4.4 * control.em) + control.buttonWidth
        height: parent.height
        anchors.right: parent.right
        radius: 4
        border.color: entry.activeFocus ? "#55ebd2" : hover.hovered ? "#666b73" : "#373a40"
        color: entry.activeFocus ? "#101115" : "transparent"

        HoverHandler { id: hover; cursorShape: Qt.IBeamCursor }
        Column {
            id: stepButtons
            width: control.buttonWidth
            height: parent.height
            anchors.right: parent.right
            spacing: 0
            Repeater {
                model: [1, -1]
                delegate: Item {
                    required property int modelData
                    width: stepButtons.width
                    height: stepButtons.height / 2
                    readonly property bool canStep: control.enabled &&
                        (modelData > 0 ? control.value < control.maximum : control.value > control.minimum)
                    Glyph {
                        anchors.centerIn: parent
                        name: "down"
                        width: parent.width
                        height: width
                        stroke: 2.8
                        color: parent.canStep ? (area.containsMouse ? "#55ebd2" : "#9a9da3") : "#41444a"
                        rotation: parent.modelData > 0 ? 180 : 0
                    }
                    MouseArea {
                        id: area
                        objectName: (parent.modelData > 0 ? "increase_" : "decrease_") + control.setting
                        anchors.fill: parent
                        property string owner: ""
                        property real amount: 0
                        enabled: parent.canStep || owner !== ""
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        function step() {
                            if (!owner || owner !== control.selectionId || !parent.canStep) {
                                repeatTimer.stop()
                                return
                            }
                            amount = control.normalized(amount + parent.modelData * control.stepSize)
                            control.adjusted(amount, false)
                        }
                        function finish() {
                            repeatTimer.stop()
                            const apply = owner !== "" && owner === control.selectionId && control.enabled
                            owner = ""
                            if (apply)
                                control.adjusted(amount, true)
                        }
                        onPressed: {
                            control.forceActiveFocus(Qt.MouseFocusReason)
                            owner = control.selectionId
                            amount = control.value
                            step()
                        }
                        pressAndHoldInterval: 400
                        onPressAndHold: repeatTimer.start()
                        onReleased: finish()
                        onCanceled: finish()
                        Timer {
                            id: repeatTimer
                            interval: 100
                            repeat: true
                            onTriggered: area.step()
                        }
                    }
                }
            }
        }
        Text {
            visible: !entry.activeFocus
            anchors.left: parent.left
            anchors.right: stepButtons.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            leftPadding: 0.48 * control.em
            text: control.formatted
            color: "#e8e9eb"
            font.pixelSize: control.em
            verticalAlignment: Text.AlignVCenter
        }
        TextInput {
            id: entry
            property string owner: ""
            objectName: "value_" + control.setting
            anchors.left: parent.left
            anchors.right: stepButtons.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            clip: true
            leftPadding: 0.48 * control.em
            rightPadding: 2
            color: "#e8e9eb"
            opacity: activeFocus ? 1 : 0
            font.pixelSize: control.em
            verticalAlignment: TextInput.AlignVCenter
            activeFocusOnTab: true
            selectByMouse: true
            selectionColor: "#2b6a61"
            selectedTextColor: "#ffffff"
            maximumLength: 10
            Accessible.name: control.label + "数值"
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            validator: RegularExpressionValidator { regularExpression: /[+-]?\d*([.,]\d*)?/ }

            onActiveFocusChanged: {
                if (activeFocus) {
                    owner = control.selectionId
                    text = control.value.toFixed(control.decimals)
                    selectAll()
                } else {
                    const n = Number(text.replace(",", "."))
                    if (owner && owner === control.selectionId && enabled && text && isFinite(n)
                            && control.normalized(n) !== control.value)
                        control.adjusted(control.normalized(n), true)
                    owner = ""
                }
            }
            onAccepted: control.forceActiveFocus()
            Keys.onEscapePressed: {
                owner = ""
                control.forceActiveFocus()
            }
            Keys.onUpPressed: text = control.normalized(Number(text) + control.stepSize).toFixed(control.decimals)
            Keys.onDownPressed: text = control.normalized(Number(text) - control.stepSize).toFixed(control.decimals)
        }
    }
}
