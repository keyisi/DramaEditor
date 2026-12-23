pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: pane
    color: "#1a1c20"
    radius: 5
    clip: true
    implicitWidth: 330
    implicitHeight: 500

    property real uiScale: 1
    readonly property real em: Math.max(12, Math.min(16, width / 19, width * uiScale * 0.0396))
    readonly property real pad: Math.round(em * (width < 276 ? 0.65 : 0.9))
    readonly property real pageHeight: height - (statusHint.visible ? statusHint.height : 0)
    readonly property real room: Math.max(0, Math.min(1, (pageHeight / em - 32.9) / 4.7))
    readonly property bool shortPanel: pageHeight < 31.8 * em
    readonly property real rowGap: Math.round(em * (shortPanel ? 0.42 : 0.6 + 0.55 * room))
    readonly property var clipInfo: studio.selection || ({})
    readonly property var settings: clipInfo.settings || ({})
    readonly property string selectionId: String(clipInfo.id ?? "")
    readonly property string kind: clipInfo.kind ?? ""
    readonly property bool locked: !!studio.tracks[clipInfo.track]?.locked
    readonly property bool visual: kind === "video" || kind === "image"
    readonly property bool supported: tab === 0 ? visual || kind === "text"
                                      : tab === 1 || tab === 2 ? kind === "video" || kind === "audio"
                                      : visual
    readonly property bool editable: !!selectionId && !locked && !studio.busy && supported
    readonly property var curveKeys: ["curveShadows", "curveMid", "curveLights"]
    property int tab: 4
    property int gradeTab: 0
    property int visualTab: 4
    property bool ready: false

    function showTab(index) {
        if (index < 0 || index > 4)
            return
        if (ready && containsItem(body, Window.activeFocusItem))
            pane.forceActiveFocus()
        tab = index
        if (visual)
            visualTab = index
        scroll.contentY = 0
    }

    function choosePage() {
        if (kind === "text")
            tab = 0
        else if (kind === "audio")
            tab = 1
        else if (kind === "video" || kind === "image")
            tab = kind === "image" && (visualTab === 1 || visualTab === 2) ? 4 : visualTab
        scroll.contentY = 0
    }

    Component.onCompleted: {
        ready = true
        choosePage()
    }
    onKindChanged: {
        if (ready)
            choosePage()
    }

    function containsItem(container, item) {
        for (let parentItem = item; parentItem; parentItem = parentItem.parent) {
            if (parentItem === container)
                return true
        }
        return false
    }

    Window.onActiveFocusItemChanged: {
        const item = Window.activeFocusItem
        if (ready && scroll.contentHeight > scroll.height && containsItem(body, item)) {
            const top = item.mapToItem(scroll.contentItem, 0, 0).y
            const bottom = top + item.height
            if (top < scroll.contentY)
                scroll.contentY = Math.max(0, top - pad)
            else if (bottom > scroll.contentY + scroll.height)
                scroll.contentY = Math.min(scroll.contentHeight - scroll.height, bottom + pad - scroll.height)
        }
    }

    function edit(key, value, finalChange = true) {
        if (editable)
            studio.adjust(key, value, finalChange)
    }

    // Clicking an action must commit a focused number before that page is unloaded.
    component InspectorAction: StudioButton {
        focusPolicy: Qt.StrongFocus
    }

    component Setting: GradeSlider {
        width: parent.width
        em: pane.em
        selectionId: pane.selectionId
        value: Number(pane.settings[setting] ?? initial)
        onAdjusted: (amount, finalChange) => pane.edit(setting, amount, finalChange)
    }

    component Header: Item {
        id: header
        required property string title
        property string group: ""
        property string singleKey: ""
        property var initial: 0
        width: parent.width
        height: Math.round(1.56 * pane.em)
        Text {
            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: pane.em
            font.bold: true
            color: "#e8e9eb"
            text: header.title
        }
        InspectorAction {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: !!header.group || !!header.singleKey
            objectName: "reset_" + (header.group || header.singleKey)
            glyph: "reset"
            iconSize: Math.round(1.35 * pane.em)
            width: Math.round(1.9 * pane.em)
            height: width
            hint: "重置" + header.title
            onClicked: {
                if (header.group)
                    studio.resetGroup(header.group)
                else
                    pane.edit(header.singleKey, header.initial)
            }
        }
    }

    component Divider: Item {
        property int margin: Math.round(pane.rowGap * 1.17)
        width: parent.width
        height: margin * 2 + 1
        Rectangle { y: parent.margin; width: parent.width; height: 1; color: "#101114" }
    }

    component Group: Column {
        width: parent.width
        spacing: pane.rowGap
    }

    Rectangle {
        anchors.bottom: tabs.bottom
        width: pane.width
        height: 1
        color: "#101115"
    }
    Row {
        id: tabs
        width: parent.width
        height: Math.round(3.1 * pane.em)
        Repeater {
            model: [pane.kind === "text" ? "文本" : "视频", "音频", "变速", "动画", "调色"]
            delegate: Button {
                id: tabButton
                required property string modelData
                required property int index
                objectName: "inspectorTab_" + index
                property bool selected: pane.tab === index
                width: tabs.width / 5
                height: tabs.height
                padding: 0
                text: modelData
                onClicked: pane.showTab(index)
                contentItem: Text {
                    text: tabButton.text
                    color: tabButton.selected || tabButton.hovered || tabButton.visualFocus
                           ? "#55ebd2" : "#c6cad1"
                    font.pixelSize: pane.em
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    color: tabButton.visualFocus ? "#203632" : "transparent"
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: tabButton.selected
                        height: 2
                        width: Math.round(2.5 * pane.em)
                        color: "#55ebd2"
                    }
                }
            }
        }
    }

    Flickable {
        id: scroll
        anchors.top: tabs.bottom
        anchors.bottom: parent.bottom
        width: pane.width
        clip: true
        contentWidth: width
        contentHeight: body.height + pane.pad + Math.round(pane.pad * (0.55 + 0.45 * pane.room))
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: ScrollBar {
            visible: scroll.contentHeight > scroll.height + 1
            width: 6
            padding: 1
            policy: ScrollBar.AsNeeded
            background: null
            contentItem: Rectangle {
                radius: 2
                color: "#42454a"
            }
        }
        Column {
            id: body
            x: pane.pad
            y: pane.pad
            width: Math.max(1, scroll.width - pane.pad * 2)
            Text {
                id: statusHint
                visible: text.length > 0
                width: parent.width
                text: studio.selectedIds.length > 1
                      ? "已选 " + studio.selectedIds.length + " 个片段。水平拖动可整体移动，Delete 删除，Esc 取消选择。"
                      : !pane.selectionId || pane.kind === "gap" ? "请在时间线上选择片段"
                      : pane.locked ? "轨道已锁定，解锁后可编辑"
                      : !pane.supported ? (pane.tab === 1 || pane.tab === 2
                                          ? "请选择视频或音频片段" : "请选择视频或图片片段")
                      : ""
                font.pixelSize: pane.em
                color: "#a1a6af"
                bottomPadding: pane.pad
                wrapMode: Text.Wrap
            }
            Row {
                visible: pane.tab === 4
                width: parent.width
                spacing: (width - pane.em * 14.9) / 2
                Repeater {
                    model: ["基础调色", "LUT", "曲线"]
                    delegate: InspectorAction {
                        required property string modelData
                        required property int index
                        objectName: "gradeTab_" + index
                        width: (index === 0 ? 5.6 : 4.65) * pane.em
                        height: Math.round(2.35 * pane.em)
                        text: modelData
                        font.pixelSize: pane.em
                        active: pane.gradeTab === index
                        onClicked: {
                            pane.gradeTab = index
                            scroll.contentY = 0
                        }
                    }
                }
            }
            Divider { visible: pane.tab === 4; margin: Math.round(pane.em * (pane.shortPanel ? 0.38 : 0.75)) }
            Loader {
                width: parent.width
                enabled: pane.editable
                opacity: enabled ? 1 : 0.56
                sourceComponent: pane.tab === 0 ? (pane.kind === "text" ? captions : video)
                                 : pane.tab === 1 ? audio
                                 : pane.tab === 2 ? speed
                                 : pane.tab === 3 ? animation
                                 : pane.gradeTab === 1 ? luts
                                 : pane.gradeTab === 2 ? curves : grading
            }
        }
    }

    Component {
        id: grading
        Column {
            Group {
                Header { title: "基础调整"; group: "grade" }
                Setting { label: "色温"; setting: "temperature"; fromColor: "#2584fa"; toColor: "#ffc350" }
                Setting { label: "曝光"; setting: "exposure"; minimum: -2; maximum: 2; decimals: 2 }
                Setting { label: "对比度"; setting: "contrast" }
                Setting { label: "饱和度"; setting: "saturation"; fromColor: "#3ae3ce"; toColor: "#f850aa" }
            }
            Divider {}
            Header { title: "色彩校正"; group: "wheels" }
            Item { width: 1; height: Math.round((pane.shortPanel ? 0.5 : 0.9) * pane.em) }
            Row {
                id: wheels
                width: parent.width
                spacing: width * 0.035
                Repeater {
                    model: ["阴影", "中间调", "高光"]
                    delegate: Item {
                        id: wheelSlot
                        required property string modelData
                        required property int index
                        readonly property string prefix: ["shadow", "mid", "high"][index]
                        width: wheels.width * 0.31
                        height: wheel.height
                        GradeWheel {
                            id: wheel
                            objectName: "wheel_" + wheelSlot.prefix
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.floor(parent.width * (0.82 + 0.18 * pane.room))
                            em: pane.em
                            label: wheelSlot.modelData
                            selectionId: pane.selectionId
                            valueX: Number(pane.settings[wheelSlot.prefix + "X"] ?? 0)
                            valueY: Number(pane.settings[wheelSlot.prefix + "Y"] ?? 0)
                            onAdjusted: (dx, dy, finalChange) => {
                                // The last coordinate commits both axes in one undo step.
                                pane.edit(wheelSlot.prefix + "X", dx, false)
                                pane.edit(wheelSlot.prefix + "Y", dy, finalChange)
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: curves
        Group {
            Header { title: "亮度曲线"; group: "curve" }
            ToneCurve {
                objectName: "toneCurve"
                width: parent.width
                selectionId: pane.selectionId
                shadows: Number(pane.settings.curveShadows ?? 0)
                midtones: Number(pane.settings.curveMid ?? 0)
                lights: Number(pane.settings.curveLights ?? 0)
                onAdjusted: (index, offset, finalChange) => pane.edit(pane.curveKeys[index], offset, finalChange)
            }
            Setting { label: "阴影"; setting: "curveShadows"; minimum: -40; maximum: 40 }
            Setting { label: "中间调"; setting: "curveMid"; minimum: -40; maximum: 40 }
            Setting { label: "高光"; setting: "curveLights"; minimum: -40; maximum: 40 }
        }
    }

    Component {
        id: luts
        Group {
            Header { title: "LUT 风格"; singleKey: "lut"; initial: "none" }
            Grid {
                id: swatches
                width: parent.width
                columns: width < 270 ? 2 : 3
                columnSpacing: Math.round(0.72 * pane.em)
                rowSpacing: pane.em
                Repeater {
                    // A single illustration with six palettes makes styles comparable.
                    model: [
                        ["none", "原色", "#6291bd", "#f4d5ad", "#648c8e", "#254352"],
                        ["cinema", "电影", "#165b72", "#ffd195", "#357272", "#092b39"],
                        ["warm", "暖调", "#c78273", "#ffde94", "#ae6649", "#5c302d"],
                        ["cool", "冷调", "#455ca2", "#bbebff", "#4978a5", "#173558"],
                        ["mono", "黑白", "#777777", "#eeeeee", "#777777", "#222222"],
                        ["vintage", "复古", "#97898b", "#f5d9ac", "#9f8069", "#504144"]
                    ]
                    delegate: Button {
                        id: style
                        required property var modelData
                        readonly property bool current: (pane.settings.lut ?? "none") === modelData[0]
                        objectName: "lut_" + modelData[0]
                        text: modelData[1]
                        width: Math.floor((swatches.width + swatches.columnSpacing) / swatches.columns
                                          - swatches.columnSpacing)
                        height: Math.round(width * 0.56 + pane.em * 2.2)
                        padding: 4
                        onClicked: pane.edit("lut", modelData[0])
                        background: Rectangle {
                            radius: 5
                            color: style.current ? "#20413e" : "#24272d"
                            border.color: style.current || style.visualFocus ? "#55ebd2"
                                          : style.hovered ? "#a1a6af" : "transparent"
                        }
                        contentItem: Item {
                            Canvas {
                                width: parent.width
                                height: parent.height - pane.em * 1.7
                                onPaint: {
                                    if (width <= 0 || height <= 0)
                                        return
                                    const ctx = getContext("2d")
                                    const palette = style.modelData
                                    const sky = ctx.createLinearGradient(0, 0, 0, height * 0.75)
                                    sky.addColorStop(0, palette[2])
                                    sky.addColorStop(1, palette[3])
                                    ctx.fillStyle = sky
                                    ctx.fillRect(0, 0, width, height)
                                    ctx.fillStyle = palette[3]
                                    ctx.beginPath()
                                    ctx.arc(width * 0.7, height * 0.42, height * 0.17, 0, 2 * Math.PI)
                                    ctx.fill()
                                    ctx.fillStyle = palette[4]
                                    ctx.beginPath()
                                    ctx.moveTo(0, height * 0.63)
                                    ctx.lineTo(width * 0.28, height * 0.35)
                                    ctx.lineTo(width * 0.61, height * 0.71)
                                    ctx.lineTo(width, height * 0.5)
                                    ctx.lineTo(width, height)
                                    ctx.lineTo(0, height)
                                    ctx.fill()
                                    ctx.fillStyle = palette[5]
                                    ctx.beginPath()
                                    ctx.moveTo(0, height * 0.58)
                                    ctx.lineTo(width * 0.45, height * 0.83)
                                    ctx.lineTo(width, height * 0.62)
                                    ctx.lineTo(width, height)
                                    ctx.lineTo(0, height)
                                    ctx.fill()
                                }
                            }
                            Text {
                                text: style.text
                                color: style.current ? "#55ebd2" : "#e8e9eb"
                                font.pixelSize: pane.em
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: video
        Group {
            Header { title: "画面变换"; group: "video" }
            Setting {
                label: "缩放"; setting: "scale"; minimum: studio.minimumScale
                maximum: studio.maximumScale; initial: 100; suffix: "%"
            }
            Setting { label: "位置 X"; setting: "positionX"; suffix: "%" }
            Setting { label: "位置 Y"; setting: "positionY"; suffix: "%" }
            Setting { label: "旋转"; setting: "rotate"; minimum: -180; maximum: 180; suffix: "°" }
            Setting { label: "不透明度"; setting: "opacity"; minimum: 0; initial: 100; suffix: "%" }
            Row {
                width: parent.width
                spacing: pane.pad
                InspectorAction {
                    objectName: "flipX"
                    width: (parent.width - parent.spacing) / 2
                    text: "水平翻转"
                    soft: true
                    active: !!pane.settings.flipX
                    onClicked: pane.edit("flipX", !active)
                }
                InspectorAction {
                    objectName: "flipY"
                    width: (parent.width - parent.spacing) / 2
                    text: "垂直翻转"
                    soft: true
                    active: !!pane.settings.flipY
                    onClicked: pane.edit("flipY", !active)
                }
            }
        }
    }

    Component {
        id: audio
        Group {
            Header { title: "音量与淡化"; group: "audio" }
            Setting { label: "增益 dB"; setting: "gain"; minimum: -60; maximum: 12; decimals: 1 }
            Setting { label: "淡入"; setting: "fadeIn"; minimum: 0; maximum: 5; decimals: 2; suffix: " s" }
            Setting { label: "淡出"; setting: "fadeOut"; minimum: 0; maximum: 5; decimals: 2; suffix: " s" }
            InspectorAction {
                objectName: "muted"
                width: parent.width
                glyph: active ? "mute" : "volume"
                text: active ? "取消静音" : "静音"
                soft: true
                active: !!pane.settings.muted
                onClicked: pane.edit("muted", !active)
            }
        }
    }

    Component {
        id: speed
        Group {
            Header { title: "常规变速"; singleKey: "speed"; initial: 1 }
            Setting {
                label: "倍速"
                setting: "speed"
                minimum: 0.25
                maximum: 4
                initial: 1
                decimals: 2
                suffix: "×"
            }
            Row {
                id: presets
                width: parent.width
                spacing: Math.round(pane.em * 0.35)
                Repeater {
                    model: [0.5, 1, 1.5, 2, 4]
                    delegate: InspectorAction {
                        required property real modelData
                        objectName: "speed_" + modelData
                        width: (presets.width - presets.spacing * 4) / 5
                        leftPadding: 1
                        rightPadding: 1
                        text: modelData + "×"
                        active: Number(pane.settings.speed ?? 1) === modelData
                        soft: true
                        onClicked: pane.edit("speed", modelData)
                    }
                }
            }
        }
    }

    Component {
        id: animation
        Group {
            Header { title: "画面动画"; group: "animation" }
            Repeater {
                model: [["none", "无动画"], ["fade", "淡入淡出"], ["zoomIn", "放大"],
                        ["zoomOut", "缩小"], ["slide", "滑入"]]
                delegate: InspectorAction {
                    required property var modelData
                    objectName: "animation_" + modelData[0]
                    width: parent.width
                    active: (pane.settings.animation ?? "none") === modelData[0]
                    text: modelData[1]
                    glyph: active ? "check" : ""
                    soft: true
                    onClicked: pane.edit("animation", modelData[0])
                }
            }
        }
    }

    Component {
        id: captions
        Group {
            Header { title: "字幕内容" }
            ScrollView {
                width: parent.width
                height: pane.em * 7
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                TextArea {
                    id: caption
                    objectName: "captionText"
                    property string owner: ""
                    readonly property string clipId: pane.selectionId
                    readonly property string saved: pane.clipInfo.text ?? pane.clipInfo.name ?? ""
                    color: "#e8e9eb"
                    font.pixelSize: pane.em
                    padding: pane.pad
                    selectionColor: "#2b6a61"
                    selectedTextColor: "#ffffff"
                    placeholderText: "输入字幕"
                    placeholderTextColor: "#a1a6af"
                    textFormat: TextEdit.PlainText
                    wrapMode: TextArea.Wrap
                    selectByMouse: true
                    background: Rectangle {
                        radius: 4
                        color: "#131519"
                        border.color: caption.activeFocus ? "#55ebd2" : "#373a40"
                    }
                    Component.onCompleted: text = saved
                    onSavedChanged: {
                        if (!activeFocus)
                            text = saved
                    }
                    onClipIdChanged: {
                        owner = ""
                        focus = false
                        text = saved
                    }
                    onActiveFocusChanged: {
                        if (activeFocus) {
                            owner = clipId
                        } else {
                            if (pane.editable && owner && owner === clipId && text !== saved)
                                studio.editCaption(owner, text)
                            owner = ""
                            text = saved
                        }
                    }
                    Keys.onEscapePressed: {
                        owner = ""
                        pane.forceActiveFocus()
                    }
                    Keys.onPressed: event => {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && (event.modifiers & Qt.ControlModifier)) {
                            pane.forceActiveFocus()
                            event.accepted = true
                        }
                    }
                }
            }
            StudioButton {
                objectName: "applyCaption"
                width: parent.width
                text: "应用字幕"
                primary: true
                enabled: caption.text !== caption.saved
                hint: "应用字幕  Ctrl+Enter"
                onClicked: pane.forceActiveFocus()
            }
            Setting { label: "字号"; setting: "fontSize"; minimum: 18; maximum: 120; initial: 54 }
            Setting { label: "垂直位置"; setting: "textY"; minimum: 5; maximum: 95; initial: 86; suffix: "%" }
        }
    }
}
