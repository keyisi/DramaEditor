pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: pane

    signal captionRequested()
    signal cropRequested()
    signal settingsRequested()
    signal linkRequested()
    signal speedRequested()

    property string tool: "select"
    readonly property bool blade: tool === "blade"
    onToolChanged: {
        if (surface.mode) surface.reset()
        if (tool === "hand") studio.notify("抓手工具 · 拖动平移时间线，V 返回选择")
        if (tool === "zoom") studio.notify("缩放工具 · 单击放大，Alt+单击缩小，V 返回选择")
    }
    readonly property bool snapping: studio.snapping
    property bool compact: false
    property real uiScale: 1
    readonly property color accent: "#55ebd2"
    readonly property color markerColor: "#ffd079"
    readonly property real em: Math.max(12, Math.min(16, width * uiScale * 0.0091))
    readonly property int labelWidth: Math.max(Math.ceil(em * 8.4), Math.round(width * 0.094))
    readonly property var lanes: studio.trackOrder
    readonly property int rate: Math.max(1, Math.round(studio.fps))
    readonly property int duration: studio.frames
    readonly property int currentFrame: studio.frame
    readonly property var chosen: studio.selection
    readonly property var selected: new Set(studio.selectedIds)
    readonly property var highlighted: surface.boxActive ? surface.intersections() : selected
    readonly property bool multi: selected.size > 1
    readonly property bool canRemove: (multi && !studio.busy) || editable
    readonly property bool editable: !!chosen.id && !locked(chosen.track) && !studio.busy
    readonly property bool canSplit: editable && currentFrame > chosen.start
                                     && currentFrame < chosen.start + chosen.length
    readonly property bool visualClip: editable && (chosen.kind === "video" || chosen.kind === "image")
    readonly property bool videoClip: editable && chosen.kind === "video"
    readonly property bool canFreeze: videoClip && currentFrame >= chosen.start
                                      && currentFrame < chosen.start + chosen.length
    readonly property bool canRetime: videoClip || (editable && chosen.kind === "audio")
    readonly property bool mirrored: !!chosen.settings?.flipX
    readonly property var markers: studio.markers
    readonly property int rulerHeight: Math.max(Math.ceil(1.9 * em), 24, Math.round(viewport.height * 0.14))
    readonly property int rowsHeight: Math.max(0, viewport.height - rulerHeight)
    // Size rows from all their clips, not just the horizontally visible page.
    // A mixed row always reserves enough room for the tallest filmstrip.
    readonly property real clipScale: Math.max(0.8, uiScale)
    readonly property int filmHeight: Math.round((compact ? 40 : 74) * clipScale)
    readonly property int soundHeight: Math.round((compact ? 31 : 51) * clipScale)
    readonly property int titleHeight: Math.round((compact ? 23 : 32) * clipScale)
    readonly property int paddingY: compact ? 1 : 2
    readonly property var rowOffsets: {
        const heights = {}
        const clips = studio.clips
        for (let k = 0; k < clips.length; ++k) {
            const c = clips[k]
            if (c.kind === "gap") continue
            const h = c.kind === "text" ? titleHeight : c.kind === "audio" ? soundHeight : filmHeight
            heights[c.track] = Math.max(heights[c.track] || 0, h + paddingY * 2)
        }
        const minHeight = Math.max(20, Math.round((compact ? 21 : 26) * clipScale))
        let total = 0
        let empty = 0
        for (const key of lanes) {
            total += heights[key] || minHeight
            if (!heights[key]) ++empty
        }
        const extra = !empty || compact ? 0 : Math.max(0, (rowsHeight - total) / empty)
        let offset = 0
        const edges = [0]
        for (const key of lanes) {
            offset += heights[key] || (minHeight + extra)
            edges.push(Math.round(offset))
        }
        return edges
    }
    readonly property int contentHeight: rowOffsets[rowOffsets.length - 1]
    readonly property int maxVerticalScroll: Math.max(0, contentHeight - rowsHeight)
    property int scrollY: 0
    onMaxVerticalScrollChanged: setVerticalScroll(scrollY)

    function setVerticalScroll(offset) {
        scrollY = Math.max(0, Math.min(Math.round(offset), maxVerticalScroll))
    }

    function revealTrack(track) {
        const i = lanes.indexOf(track)
        if (i < 0) return
        if (laneTop(i) < rulerHeight)
            setVerticalScroll(scrollY + laneTop(i) - rulerHeight)
        else if (laneTop(i + 1) > viewport.height)
            setVerticalScroll(scrollY + laneTop(i + 1) - viewport.height)
    }

    Connections {
        target: studio
        function onTrackAdded(track) { pane.revealTrack(track) }
        function onDocumentChanged() {
            if (surface.mode === "box" || surface.mode === "group") surface.reset()
            // A drop can turn a 26 px empty row into a full-height filmstrip.
            // Keep the edited clip in view once the new row offsets settle.
            const selected = studio.selection
            if (selected.id && !surface.pressed)
                Qt.callLater(pane.revealTrack, selected.track)
        }
        function onProjectOpened() {
            pane.setVerticalScroll(0)
            pane.revealTrack(pane.chosen.track || studio.activeTrack)
        }
    }

    color: "#1a1c20"
    radius: 5
    clip: true
    implicitHeight: 320

    function locked(track) {
        return !!studio.tracks[track]?.locked
    }

    function laneTop(i) {
        return rulerHeight + (rowOffsets[i] ?? 0) - scrollY
    }

    function laneHeight(i) {
        return laneTop(i + 1) - laneTop(i)
    }

    function laneAt(y) {
        if (y < rulerHeight || y >= viewport.height)
            return ""
        for (let i = 0; i < lanes.length; ++i) {
            if (y >= laneTop(i) && y < laneTop(i + 1))
                return lanes[i]
        }
        return ""
    }

    function timecode(frame) {
        // Reading the property keeps stationary ruler labels live when the format changes.
        return studio.timeDisplay ? studio.timecode(Math.round(frame)) : ""
    }

    // Use viewport coordinates even for a multi-hour timeline. Zero manualScale
    // keeps the project fitted through window resizes and edits.
    property real manualScale: 0
    property real scrollX: 0
    readonly property real fitScale: Math.min(32, Math.max(1, viewport.width - 1)
                                              / (duration > 0 ? duration : 20 * rate))
    readonly property real pxPerFrame: manualScale > 0 ? Math.max(fitScale / 4, manualScale) : fitScale
    readonly property real extent: duration * pxPerFrame
    readonly property real maxScroll: Math.max(0, extent + 1 - viewport.width)
    readonly property real headX: Math.round(currentFrame * pxPerFrame - scrollX)
    readonly property real tickFrames: tickInterval()
    readonly property real tickWidth: tickFrames * pxPerFrame
    readonly property int subdivisions: {
        for (let n = 10; n > 1; --n) {
            if (tickFrames % n === 0)
                return n
        }
        return 1
    }

    function setScroll(offset) {
        scrollX = Math.max(0, Math.min(offset, maxScroll))
    }

    function frameAt(x) {
        return Math.max(0, Math.round((scrollX + x) / pxPerFrame))
    }

    // Build once per gesture. A long clip can snap at its far end even if
    // that edge lies outside the visible pages used for rendering.
    readonly property var snapPoints: {
        if (!snapping || (!surface.moving && !dropTarget.over))
            return []
        const points = [0]
        if (studio.hasTimelineRange)
            points.push(studio.timelineIn, studio.timelineOut)
        for (const marker of markers)
            points.push(marker.frame)
        const excluded = surface.clipId
        for (const clip of studio.clips) {
            if (clip.id !== excluded && clip.kind !== "gap" && !(surface.mode === "group" && selected.has(clip.id)))
                points.push(clip.start, clip.start + clip.length)
        }
        return points.sort((a, b) => a - b)
    }

    function nearestSnap(frame, span, minimum, maximum) {
        const points = snapPoints
        let best = null
        function consider(edge, target) {
            const offset = target - edge
            if (frame + offset < minimum || frame + offset > maximum)
                return
            if (Math.abs(offset) * pxPerFrame < 8 && (!best || Math.abs(offset) < Math.abs(best.offset)))
                best = { at: target, offset }
        }
        function checkEdge(edge) {
            consider(edge, currentFrame)
            let lo = 0, hi = points.length
            while (lo < hi) {
                const mid = Math.floor((lo + hi) / 2)
                if (points[mid] < edge) lo = mid + 1
                else hi = mid
            }
            if (lo > 0) consider(edge, points[lo - 1])
            if (lo < points.length) consider(edge, points[lo])
        }
        checkEdge(frame)
        if (span > 0) checkEdge(frame + span)
        return best
    }

    function fit() {
        manualScale = 0
        scrollX = 0
    }

    function zoomTo(scale, anchor) {
        const x = anchor !== undefined ? anchor
                    : headX >= 0 && headX < viewport.width ? headX : viewport.width / 2
        const at = (scrollX + x) / pxPerFrame
        manualScale = Math.max(fitScale / 4, Math.min(48, scale))
        setScroll(at * pxPerFrame - x)
    }

    function zoomBy(direction) {
        zoomTo(pxPerFrame * Math.pow(1.4, direction))
    }

    function tickInterval() {
        const minimum = 5.1 * em / pxPerFrame
        const frames = [1, 2, 5, 10, 15, 20, 30]
        for (const f of frames) {
            if (f < rate && f >= minimum)
                return f
        }
        const seconds = [1, 2, 5, 10, 15, 20, 30, 60, 120, 300, 600, 900,
                         1800, 3600, 7200, 14400, 21600, 43200]
        for (const s of seconds) {
            if (s * rate >= minimum)
                return s * rate
        }
        return 43200 * rate
    }

    onMaxScrollChanged: setScroll(scrollX)
    onCurrentFrameChanged: {
        if (surface.pressed || maxScroll <= 0)
            return
        const position = currentFrame * pxPerFrame - scrollX
        if (position < 0 || position >= viewport.width)
            setScroll(currentFrame * pxPerFrame - viewport.width * (studio.playing ? 0.12 : 0.5))
    }

    // Fetch the adjacent pages once per scroll page. The mouse grab belongs
    // to the viewport, so rebuilding this list cannot interrupt a gesture.
    readonly property int page: Math.floor(scrollX / Math.max(1, viewport.width))
    readonly property var segments: {
        const first = (page - 1) * viewport.width / pxPerFrame
        const last = (page + 2) * viewport.width / pxPerFrame
        const clips = studio.clips
        const all = []
        const detailed = []
        const tiny = []
        for (let i = 0; i < clips.length; ++i) {
            const c = clips[i]
            // Internal anchor gaps may share a row with real media.
            if (c.kind === "gap") continue
            if (c.start < last && c.start + c.length > first) {
                all.push(c)
                if (c.length * pxPerFrame < 8)
                    tiny.push(c)
                else
                    detailed.push(c)
            }
        }
        return { all, detailed, tiny }
    }

    function clipHeight(kind) {
        return kind === "text" ? titleHeight : kind === "audio" ? soundHeight : filmHeight
    }

    function hit(x, y) {
        const key = laneAt(y)
        if (!key)
            return null
        const at = (x + scrollX) / pxPerFrame
        const row = lanes.indexOf(key)
        const dy = Math.abs(y - laneTop(row) - laneHeight(row) / 2)
        let candidate = null
        const clips = segments.all
        for (let i = clips.length - 1; i >= 0; --i) {
            const c = clips[i]
            if (c.track === key && dy <= clipHeight(c.kind) / 2 && at >= c.start && at < c.start + c.length) {
                if (selected.has(c.id))
                    return c
                if (!candidate)
                    candidate = c
            }
        }
        return candidate
    }

    component Tool: StudioButton {
        width: text.length ? implicitWidth : Math.min(Math.round(pane.em * 2.45), Math.floor(toolbar.width * 0.034))
        height: Math.round(pane.em * 2.1)
        iconSize: Math.round(pane.em * 1.35)
        font.pixelSize: Math.round(pane.em * 0.9)
        spacing: 5
        leftPadding: text.length ? 8 : 3
        anchors.verticalCenter: parent.verticalCenter
    }

    component Divider: Rectangle {
        width: 1
        height: Math.round(1.35 * pane.em)
        color: "#393c42"
        anchors.verticalCenter: parent.verticalCenter
    }

    component EditItem: MenuItem {
        id: option
        required property string glyph
        property string shortcutHint
        property bool clipOnly: true
        visible: !clipOnly || editMenu.hasClip
        height: clipOnly && !editMenu.hasClip ? 0 : Math.max(28, Math.round(pane.em * 2))
        leftPadding: 38
        rightPadding: 12
        font.pixelSize: Math.round(pane.em * 0.94)
        opacity: enabled ? 1 : 0.4
        Glyph {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(pane.em * 1.15)
            height: width
            name: option.glyph
            color: option.highlighted ? pane.accent : "#c7cacf"
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: option.shortcutHint
            font.pixelSize: Math.round(pane.em * 0.84)
            color: "#b6bac4"
        }
    }

    Item {
        id: toolbar
        anchors.left: parent.left
        anchors.right: parent.right
        height: Math.round(Math.max(34, Math.min(pane.em * 3.45, pane.height * 0.2)))
        readonly property int gap: Math.round(Math.min(pane.em * 0.65, width * 0.0045))
        readonly property bool labels: width >= 96 * pane.em

        Row {
            anchors.left: parent.left
            anchors.leftMargin: Math.round(pane.em)
            height: parent.height
            spacing: toolbar.gap

            Tool {
                glyph: "pointer"
                active: pane.tool === "select"
                hint: "选择工具 (V) · 从空白处拖动框选，Ctrl 增减，Shift 加选"
                onClicked: pane.tool = "select"
            }
            Tool {
                glyph: "scissors"
                active: pane.blade
                hint: "剃刀工具 (B / C) · 点击片段分割"
                onClicked: pane.tool = pane.blade ? "select" : "blade"
            }
            Divider {}
            Tool {
                objectName: "timelineSplit"
                glyph: "split"
                text: toolbar.labels ? "分割" : ""
                enabled: pane.chosen.id ? pane.canSplit : pane.duration > 0 && !studio.busy
                hint: "在播放头处分割 (Ctrl+B / Ctrl+K) · 未选择时分割所有未锁定轨道"
                onClicked: studio.split()
            }
            Tool {
                objectName: "timelineTrimLeft"
                glyph: "trimLeft"
                enabled: pane.canSplit
                hint: "剪掉播放头左侧 (Q)"
                onClicked: studio.trimAtPlayhead(true)
            }
            Tool {
                objectName: "timelineTrimRight"
                glyph: "trimRight"
                enabled: pane.canSplit
                hint: "剪掉播放头右侧 (W)"
                onClicked: studio.trimAtPlayhead(false)
            }
            Tool {
                glyph: "copy"
                enabled: pane.editable
                hint: "复制片段 (Ctrl+D)"
                onClicked: studio.duplicate()
            }
            Tool {
                objectName: "timelineDelete"
                glyph: "delete"
                enabled: pane.canRemove
                hint: pane.multi ? "删除已选的 " + pane.selected.size + " 个片段，保留其他片段位置" : "删除片段 (Delete)"
                onClicked: studio.remove()
            }
            Divider {}
            Tool {
                objectName: "timelineSpeed"
                glyph: "speed"
                text: toolbar.labels ? "变速" : ""
                enabled: pane.canRetime
                hint: "调整片段速度"
                onClicked: pane.speedRequested()
            }
            Tool {
                objectName: "timelineReverse"
                glyph: "reverse"
                text: toolbar.labels ? "倒放" : ""
                enabled: pane.videoClip
                hint: "倒放视频和原声"
                onClicked: studio.reverseClip()
            }
            Tool {
                objectName: "timelineFreeze"
                glyph: "freeze"
                text: toolbar.labels ? "定格" : ""
                enabled: pane.canFreeze
                hint: "在播放头处定格画面"
                onClicked: studio.freezeFrame()
            }
            Tool {
                objectName: "timelineMirror"
                glyph: "mirror"
                text: toolbar.labels ? "镜像" : ""
                enabled: pane.visualClip
                active: pane.mirrored
                hint: active ? "取消水平镜像" : "水平镜像"
                onClicked: studio.toggleMirror()
            }
            Tool {
                glyph: "crop"
                enabled: pane.visualClip
                hint: "裁剪画面"
                onClicked: pane.cropRequested()
            }
            Tool {
                glyph: "link"
                hint: "分离或合回音频"
                onClicked: pane.linkRequested()
            }
            Divider {}
            Tool {
                glyph: "text"
                enabled: !!studio.activeTrack && !pane.locked(studio.activeTrack) && !studio.busy
                hint: "添加字幕"
                onClicked: pane.captionRequested()
            }
            Tool {
                objectName: "timelineAddMarker"
                glyph: "marker"
                enabled: pane.duration > 0 && !studio.busy
                hint: "在播放头处添加标记 (M)"
                onClicked: studio.addMarker()
            }
            Tool {
                glyph: "sliders"
                hint: "项目设置"
                onClicked: pane.settingsRequested()
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: Math.round(pane.em)
            height: parent.height
            spacing: toolbar.gap

            Tool {
                objectName: "timelineSnap"
                glyph: "snap"
                text: toolbar.labels ? (pane.snapping ? "吸附开" : "吸附关") : ""
                enabled: !studio.busy
                active: pane.snapping
                ink: pane.snapping ? pane.accent : "#9ba0aa"
                hint: pane.snapping ? "吸附已开 (S) · 按住 Alt 可临时自由拖动"
                                    : "吸附已关 (S) · 松开时按所在帧放置"
                onClicked: studio.toggleSnapping()
            }
            Divider {}
            Tool {
                glyph: "minus"
                enabled: pane.pxPerFrame > pane.fitScale / 4
                hint: "缩小时间线 (−)"
                onClicked: pane.zoomBy(-1)
            }
            Slider {
                id: zoom
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round(Math.min(10 * pane.em, 0.12 * toolbar.width))
                height: 24
                padding: 0
                leftPadding: 0
                rightPadding: 0
                hoverEnabled: true
                Accessible.name: "时间线缩放"
                ToolTip.visible: hovered && !pressed
                ToolTip.text: "按住 Ctrl 滚动鼠标滚轮缩放"
                ToolTip.delay: 600
                readonly property real pivot: 0.34
                readonly property real ratio: 48 / pane.fitScale
                value: pane.pxPerFrame <= pane.fitScale
                       ? pivot * (1 + Math.log(pane.pxPerFrame / pane.fitScale) / Math.log(4))
                       : pivot + (1 - pivot) * Math.log(pane.pxPerFrame / pane.fitScale) / Math.log(ratio)
                onMoved: pane.zoomTo(pane.fitScale * (value <= pivot
                                      ? Math.pow(4, value / pivot - 1)
                                      : Math.pow(ratio, (value - pivot) / (1 - pivot))))
                background: Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 4
                    radius: 2
                    color: "#aaaaaa"
                }
                handle: Rectangle {
                    x: zoom.visualPosition * (zoom.width - width)
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.round(pane.em * 0.9)
                    height: width
                    radius: width / 2
                    color: zoom.pressed || zoom.visualFocus ? pane.accent : "#eeeeee"
                }
            }
            Tool {
                glyph: "plus"
                enabled: pane.pxPerFrame < 48
                hint: "放大时间线 (+)"
                onClicked: pane.zoomBy(1)
            }
            Tool {
                glyph: "fit"
                hint: "适配全部片段 (Shift+Z)"
                onClicked: pane.fit()
            }
            Divider {}
            Tool {
                glyph: "grid"
                active: pane.compact
                hint: pane.compact ? "展开轨道" : "紧凑轨道"
                onClicked: pane.compact = !pane.compact
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: "#101115"
        }
    }

    StudioButton {
        id: addTrack
        objectName: "timelineAddTrack"
        y: toolbar.height + 1
        x: 3
        width: pane.labelWidth - 6
        height: pane.rulerHeight - 2
        iconSize: Math.round(pane.em * 1.1)
        font.pixelSize: Math.round(pane.em)
        glyph: "plus"
        text: "轨道"
        soft: true
        hint: "添加通用轨道 · 右键轨道名称可删除轨道"
        enabled: !studio.busy
        onClicked: studio.addTrack()
    }

    Menu {
        id: trackMenu
        objectName: "timelineTrackMenu"
        property string track: ""
        function showFor(name, x, y) {
            track = name
            popup(x, y)
        }
        width: Math.max(200, Math.round(15 * pane.em))
        palette.window: "#27292f"
        palette.button: "#27292f"
        palette.buttonText: "#e8e9eb"
        palette.windowText: "#e8e9eb"
        palette.text: "#e8e9eb"
        palette.highlight: "#20413e"
        palette.highlightedText: pane.accent
        MenuItem {
            objectName: "timelineAddTrackFromMenu"
            text: "添加轨道"
            font.pixelSize: Math.round(pane.em)
            enabled: !studio.busy
            onTriggered: studio.addTrack()
        }
        MenuSeparator {}
        MenuItem {
            objectName: "timelineRemoveTrack"
            text: "删除" + (pane.lanes.indexOf(trackMenu.track) >= 0 ? studio.trackLabel(trackMenu.track) : "轨道")
                  + (pane.locked(trackMenu.track) ? "（已锁定）" : "")
            font.pixelSize: Math.round(pane.em)
            enabled: pane.lanes.indexOf(trackMenu.track) >= 0 && !studio.busy && !pane.locked(trackMenu.track)
            onTriggered: studio.removeTrack(trackMenu.track)
        }
    }

    Item {
        y: toolbar.height + pane.rulerHeight
        width: pane.width
        height: pane.rowsHeight
        clip: true
        Item {
            width: pane.labelWidth
            height: parent.height
            WheelHandler {
                onWheel: function(event) {
                    pane.setVerticalScroll(pane.scrollY - (event.pixelDelta.y || event.angleDelta.y / 2))
                }
            }
        }
        Repeater {
            model: pane.lanes
            delegate: Rectangle {
                id: lane
                required property string modelData
                required property int index
                readonly property bool locked: pane.locked(modelData)
                readonly property bool shown: studio.tracks[modelData]?.visible !== false
                readonly property bool current: studio.activeTrack === modelData
                readonly property string label: pane.lanes[index] === modelData ? studio.trackLabel(modelData) : ""
                readonly property int buttonSize: Math.max(6, Math.min(Math.round(2 * pane.em), height - 1))
                y: pane.laneTop(index) - pane.rulerHeight
                width: pane.width
                height: pane.laneHeight(index)
                color: current ? "#1b2629" : "#17191d"

                MouseArea {
                    objectName: "timelineTrack_" + lane.modelData
                    width: pane.labelWidth
                    height: parent.height
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    hoverEnabled: true
                    cursorShape: Qt.ArrowCursor
                    Accessible.name: lane.label
                    ToolTip.visible: containsMouse && !trackMenu.visible
                    ToolTip.delay: 550
                    ToolTip.text: lane.label + " · 单击选中，右键添加或删除轨道"
                    onClicked: function(mouse) {
                        if (!studio.busy) {
                            if (!studio.sourceId && (pane.multi || pane.chosen.id && pane.chosen.track !== lane.modelData))
                                studio.select("")
                            studio.selectTrack(lane.modelData)
                        }
                        if (mouse.button !== Qt.RightButton) return
                        const p = mapToItem(pane, mouse.x, mouse.y)
                        trackMenu.showFor(lane.modelData, p.x, p.y)
                    }
                }

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    x: spacing
                    spacing: Math.max(1, Math.round((pane.labelWidth - lane.buttonSize * 2
                                                      - code.width) / 4))
                    StudioButton {
                        anchors.verticalCenter: parent.verticalCenter
                        width: lane.buttonSize
                        height: width
                        iconSize: Math.round(Math.min(height - 4, pane.em * 1.35))
                        glyph: lane.locked ? "lock" : "unlock"
                        hint: (lane.locked ? "解锁 " : "锁定 ") + lane.label
                        enabled: !studio.busy
                        active: lane.locked
                        onVisualFocusChanged: if (visualFocus) pane.revealTrack(lane.modelData)
                        onClicked: studio.toggleLock(lane.modelData)
                    }
                    StudioButton {
                        anchors.verticalCenter: parent.verticalCenter
                        width: lane.buttonSize
                        height: width
                        iconSize: Math.round(Math.min(height - 4, pane.em * 1.35))
                        glyph: lane.shown ? "eye" : "hidden"
                        hint: (lane.shown ? "隐藏并静音 " : "恢复画面和声音 ") + lane.label
                        enabled: !studio.busy
                        active: !lane.shown
                        onVisualFocusChanged: if (visualFocus) pane.revealTrack(lane.modelData)
                        onClicked: studio.toggleVisibility(lane.modelData)
                    }
                    Text {
                        id: code
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.round(4 * pane.em)
                        text: lane.label
                        color: !lane.shown ? "#92969e" : lane.current ? pane.accent : "#e8e9eb"
                        font.pixelSize: Math.round(0.93 * pane.em)
                    }
                }

                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: "#101114"
                }
            }
        }
    }

    Item {
        id: viewport
        x: pane.labelWidth
        y: toolbar.height
        width: Math.max(0, pane.width - x - verticalScroll.width)
        height: Math.max(0, pane.height - y - (scrollbar.visible ? scrollbar.height : 0))
        clip: true

        Rectangle {
            y: pane.rulerHeight
            width: parent.width
            height: pane.rowsHeight
            color: "#252525"
        }
        Repeater {
            model: pane.lanes
            delegate: Rectangle {
                required property int index
                y: pane.laneTop(index)
                width: viewport.width
                height: pane.laneHeight(index)
                visible: index % 2 === 1 && y < viewport.height && y + height > pane.rulerHeight
                color: "#292929"
            }
        }

        Rectangle {
            id: ruler
            z: 4
            color: pane.color
            width: parent.width
            height: pane.rulerHeight
            clip: true
            readonly property int first: Math.max(0, Math.floor(pane.scrollX / pane.tickWidth))

            Rectangle {
                objectName: "timelineRangeBand"
                visible: studio.hasTimelineRange
                readonly property real leading: studio.timelineIn * pane.pxPerFrame - pane.scrollX
                readonly property real trailing: studio.timelineOut * pane.pxPerFrame - pane.scrollX
                x: Math.max(-2, leading)
                width: Math.max(0, Math.min(ruler.width + 2, trailing) - x)
                height: ruler.height
                color: "#2222b69f"
                Rectangle {
                    width: parent.width
                    height: 2
                    color: pane.accent
                    anchors.bottom: parent.bottom
                }
                Rectangle { width: 2; height: parent.height; color: pane.accent }
                Rectangle { width: 2; height: parent.height; color: pane.accent; anchors.right: parent.right }
            }

            Repeater {
                model: Math.ceil(ruler.width / pane.tickWidth) + 1
                delegate: Item {
                    id: mark
                    required property int index
                    readonly property int number: ruler.first + index
                    x: Math.round(number * pane.tickWidth - pane.scrollX)
                    width: pane.tickWidth
                    height: ruler.height

                    Text {
                        y: Math.round(parent.height * 0.15)
                        text: pane.timecode(mark.number * pane.tickFrames)
                        color: "#c7cacf"
                        font.family: "Arial"
                        font.pixelSize: Math.round(pane.em * 0.83)
                    }
                    Repeater {
                        model: pane.subdivisions
                        delegate: Rectangle {
                            required property int index
                            x: Math.round(index * mark.width / pane.subdivisions)
                            y: mark.height - height
                            width: 1
                            height: Math.round(ruler.height * 0.18)
                            color: "#777777"
                        }
                    }
                }
            }
        }

        Text {
            visible: (!pane.lanes.length || pane.duration === 0) && !dropTarget.over
            y: pane.rulerHeight
            height: pane.rowsHeight
            anchors.horizontalCenter: parent.horizontalCenter
            text: pane.lanes.length ? "将视频、音频、图片或字幕拖到任意轨道"
                                    : "点击左上角「＋ 轨道」开始剪辑"
            color: "#a1a6af"
            font.pixelSize: Math.round(pane.em)
            verticalAlignment: Text.AlignVCenter
        }

        // Clips narrower than the trim handles still participate in hit
        // testing. Draw them in one pass until zoom reveals their content.
        Canvas {
            id: overview
            anchors.fill: parent
            readonly property var clips: pane.segments.tiny
            readonly property var states: studio.tracks
            readonly property var selected: pane.highlighted
            readonly property real offset: pane.scrollX
            readonly property var lanes: pane.lanes
            readonly property int scrollY: pane.scrollY
            readonly property var edges: pane.rowOffsets
            onLanesChanged: requestPaint()
            onScrollYChanged: requestPaint()
            onEdgesChanged: requestPaint()
            visible: clips.length > 0
            onClipsChanged: requestPaint()
            onStatesChanged: requestPaint()
            onSelectedChanged: requestPaint()
            onOffsetChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onVisibleChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                const rows = {}
                for (let i = 0; i < pane.lanes.length; ++i) {
                    const lane = pane.lanes[i]
                    const h = pane.laneHeight(i)
                    rows[lane] = {
                        y: pane.laneTop(i) + pane.paddingY,
                        h: h - 2 * pane.paddingY,
                        opacity: states[lane]?.visible === false ? 0.36 : states[lane]?.locked ? 0.62 : 1
                    }
                }
                const scale = pane.pxPerFrame
                const list = clips
                const selection = []
                for (let k = 0; k < list.length; ++k) {
                    const c = list[k]
                    const x = Math.round(c.start * scale - offset)
                    if (x < -8 || x >= width)
                        continue
                    const w = Math.max(1, Math.round((c.start + c.length) * scale - offset) - x)
                    const row = rows[c.track]
                    if (!row) continue
                    ctx.globalAlpha = row.opacity
                    ctx.fillStyle = c.kind === "text" ? "#574389" : c.kind === "audio" ? "#12325a" : "#00555a"
                    const h = pane.clipHeight(c.kind)
                    ctx.fillRect(x, row.y + Math.round((row.h - h) / 2), w > 3 ? w - 1 : w, h)
                    if (selected.has(c.id))
                        selection.push({ x, w, row })
                }
                ctx.globalAlpha = 1
                ctx.fillStyle = "#55ebd2"
                for (const rect of selection)
                    ctx.fillRect(rect.x, rect.row.y, Math.max(2, rect.w), rect.row.h)
            }
        }

        Repeater {
            model: pane.segments.detailed
            delegate: Rectangle {
                id: segment
                objectName: "timelineClip_" + modelData.id
                required property var modelData
                readonly property int row: pane.lanes.indexOf(modelData.track)
                readonly property bool chosen: pane.highlighted.has(modelData.id)
                readonly property bool caption: modelData.kind === "text"
                readonly property bool sound: modelData.kind === "audio"
                readonly property real leftEdge: Math.round(modelData.start * pane.pxPerFrame - pane.scrollX)
                readonly property real rightEdge: Math.max(leftEdge + 1, Math.round((modelData.start
                                                    + modelData.length) * pane.pxPerFrame - pane.scrollX))
                readonly property int rowHeight: pane.laneHeight(row)
                readonly property real skipped: x - leftEdge
                readonly property bool hovering: surface.containsMouse
                                                && surface.underPointer?.id === modelData.id
                x: Math.max(-6, leftEdge)
                y: pane.laneTop(row) + Math.round((rowHeight - height) / 2)
                z: chosen ? 2 : 1
                width: Math.max(0, Math.min(viewport.width + 6, rightEdge - 1) - x)
                height: pane.clipHeight(modelData.kind)
                readonly property bool embeddedSound: modelData.kind === "video" && !!modelData.hasAudio
                readonly property int headerSize: Math.round((pane.compact ? 13 : 18) * pane.clipScale)
                readonly property int waveSize: sound ? height - headerSize : embeddedSound
                                                ? Math.round((pane.compact ? 9 : 17) * pane.clipScale) : 0
                visible: width > 0 && row >= 0 && y < viewport.height && y + height > pane.rulerHeight
                clip: true
                radius: Math.min(4, width / 2)
                color: caption ? "#574389" : sound ? "#102d51" : "#004c50"
                opacity: studio.tracks[modelData.track]?.visible === false ? 0.36
                         : pane.locked(modelData.track) ? 0.62
                         : surface.moving && surface.clipId === modelData.id ? 0.5 : 1

                Text {
                    objectName: "clipTitle_" + segment.modelData.id
                    x: Math.min(5, Math.floor(parent.width * 0.12))
                    width: Math.max(0, parent.width - x - 1)
                    height: segment.headerSize
                    visible: !segment.caption && width >= 5
                    text: segment.modelData.name
                    textFormat: Text.PlainText
                    maximumLineCount: 1
                    wrapMode: Text.NoWrap
                    clip: true
                    color: "#f2f9ff"
                    font.pixelSize: Math.round((pane.compact ? 10 : 11) * pane.clipScale)
                    verticalAlignment: Text.AlignVCenter
                }

                Loader {
                    y: segment.caption ? 0 : segment.headerSize
                    width: parent.width
                    height: segment.height - y - segment.waveSize
                    active: segment.width > 3 && segment.visible && !segment.sound
                    sourceComponent: segment.caption ? labelLayer : thumbnails
                    clip: true
                }

                Loader {
                    width: segment.width
                    height: segment.waveSize
                    y: segment.height - height
                    active: height > 0 && segment.width > 3 && segment.visible
                    sourceComponent: audioLayer
                }

                Component {
                    id: thumbnails
                    Item {
                        id: strip
                        readonly property int tile: Math.max(1, Math.min(segment.rightEdge - segment.leftEdge,
                                                                    Math.round(height * 1.5)))
                        readonly property real offset: segment.skipped % tile
                        Repeater {
                            model: Math.ceil((strip.width + strip.offset) / strip.tile)
                            delegate: FramePreview {
                                required property int index
                                objectName: "filmstrip_" + segment.modelData.id + "_" + index
                                x: index * strip.tile - strip.offset
                                width: strip.tile
                                height: strip.height
                                poster: segment.modelData.thumb
                                mirror: !!segment.modelData.settings?.flipX
                                assetId: segment.modelData.assetId
                                frameNumber: {
                                    const clip = segment.modelData
                                    if (clip.kind !== "video") return -1
                                    const offset = Math.min(clip.length - 1, Math.max(0,
                                        Math.floor((segment.skipped + x) / pane.pxPerFrame)))
                                    return clip.sourceIn + Math.floor(offset * clip.sourceFrames / clip.length)
                                }
                                sourceSize.width: 320
                            }
                        }
                    }
                }

                Component {
                    id: labelLayer
                    Text {
                        leftPadding: Math.round(pane.em * 0.5)
                        rightPadding: Math.round(pane.em * 0.6)
                        text: (segment.caption ? "Ｔ　" : "") + (segment.modelData.name || "间隙")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: "#e8e9eb"
                        font.pixelSize: Math.round(Math.min(pane.em, height * 0.72))
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Component {
                    id: audioLayer
                    Item {
                        objectName: "wave_" + segment.modelData.id
                        opacity: segment.modelData.settings?.muted ? 0.31 : 1
                        Canvas {
                            id: waveform
                            anchors.fill: parent
                            readonly property var samples: segment.modelData.wave
                            readonly property real sourceLength: Math.max(1, segment.modelData.assetFrames
                                                                          || segment.modelData.length)
                            readonly property real rate: (segment.modelData.sourceFrames || segment.modelData.length)
                                                         / Math.max(1, segment.modelData.length)
                            readonly property real first: (segment.modelData.sourceIn || 0)
                                                          + rate * segment.skipped / pane.pxPerFrame
                            readonly property real step: rate / pane.pxPerFrame
                            readonly property real gain: Math.pow(10, (segment.modelData.settings?.gain || 0) / 20)
                            onSamplesChanged: requestPaint()
                            onSourceLengthChanged: requestPaint()
                            onFirstChanged: requestPaint()
                            onStepChanged: requestPaint()
                            onGainChanged: requestPaint()
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                const values = samples
                                if (!values || !values.length || height < 2) return
                                const density = values.length / sourceLength
                                ctx.fillStyle = segment.sound ? "#1189bb" : "#078185"
                                // Cached peaks are square-root normalized. Map visible pixels
                                // back to the trimmed source, including retime and horizontal pan.
                                for (let x = 0; x < width; ++x) {
                                    const at = (first + x * step) * density
                                    const end = Math.min(values.length, Math.ceil(at + step * density))
                                    let peak = 0
                                    for (let i = Math.max(0, Math.floor(at)); i < end; ++i)
                                        peak = Math.max(peak, values[i])
                                    const h = Math.round(Math.min(1, peak * peak * gain) * (height - 1) * 0.85)
                                    if (h > 0) ctx.fillRect(x, height - h, 1, h)
                                }
                            }
                        }
                        Rectangle {
                            x: 2
                            width: Math.max(0, parent.width - 4)
                            y: Math.round(parent.height * 0.54)
                            height: 1
                            color: "#55daeaff"
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    radius: segment.radius
                    border.color: segment.chosen ? pane.accent
                                  : segment.hovering ? "#b1b6c0"
                                  : "transparent"
                    border.width: segment.chosen ? 2 : 1
                }
                Repeater {
                    model: segment.chosen && segment.hovering && segment.width > 18
                           && !pane.blade && pane.editable ? 2 : 0
                    delegate: Rectangle {
                        required property int index
                        x: index === 0 ? 0 : segment.width - width
                        width: 6
                        height: segment.height
                        color: pane.accent
                        Rectangle {
                            anchors.centerIn: parent
                            width: 2
                            height: Math.max(5, parent.height * 0.34)
                            radius: 1
                            color: "#115449"
                        }
                    }
                }
            }
        }

        Rectangle {
            id: playhead
            x: pane.headX - 1
            y: Math.round(pane.rulerHeight * 0.715)
            z: 5
            width: 2
            height: Math.min(viewport.height, pane.laneTop(pane.lanes.length)) - y
            color: "white"

            Canvas {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 14
                height: 14
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.fillStyle = "#ffffff"
                    ctx.beginPath()
                    ctx.moveTo(0, 0)
                    ctx.lineTo(14, 0)
                    ctx.lineTo(14, 8)
                    ctx.lineTo(7, 14)
                    ctx.lineTo(0, 8)
                    ctx.closePath()
                    ctx.fill()
                }
            }
        }

        Repeater {
            model: pane.markers
            delegate: MouseArea {
                id: marker
                required property var modelData
                objectName: "timelineMarker_" + modelData.id
                readonly property int position: Math.round(modelData.frame * pane.pxPerFrame - pane.scrollX)
                width: Math.round(pane.em * 1.25)
                height: width
                x: position - width / 2
                y: pane.rulerHeight - height
                z: 8
                visible: position >= 0 && position < viewport.width && !surface.moving && !dropTarget.over
                hoverEnabled: true
                cursorShape: Qt.ArrowCursor
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                Accessible.name: modelData.name + "  " + pane.timecode(modelData.frame)
                ToolTip.visible: containsMouse
                ToolTip.delay: 300
                ToolTip.text: Accessible.name + (studio.busy ? "" : "\n点击跳转 · 右键删除")
                onClicked: function(mouse) {
                    surface.forceActiveFocus(Qt.MouseFocusReason)
                    if (mouse.button === Qt.LeftButton)
                        studio.seek(modelData.frame)
                    else if (!studio.busy)
                        studio.removeMarker(modelData.id)
                }
                Glyph {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    width: Math.round(pane.em)
                    height: width
                    name: "rulerMarker"
                    color: marker.containsMouse ? "#fff6cf" : pane.markerColor
                }
            }
        }

        Rectangle {
            z: 3
            objectName: "timelineDragPreview"
            visible: surface.moving && surface.mode !== "group" && row >= 0
            readonly property int row: pane.lanes.indexOf(surface.targetTrack)
            readonly property real leftEdge: surface.previewStart * pane.pxPerFrame - pane.scrollX
            readonly property real rightEdge: leftEdge + surface.previewLength * pane.pxPerFrame
            x: Math.max(-4, leftEdge)
            width: Math.max(1, Math.min(viewport.width + 4, rightEdge) - x)
            y: pane.laneTop(row) + Math.round(pane.laneHeight(row) * 0.06)
            height: Math.round(pane.laneHeight(row) * 0.88)
            color: surface.allowed ? "#3355ebd2" : "#33ff908e"
            border.color: surface.allowed ? pane.accent : "#ff908e"
            border.width: 2
        }
        Repeater {
            model: surface.mode === "group" && surface.moving ? surface.groupClips : []
            delegate: Rectangle {
                required property var modelData
                readonly property int row: pane.lanes.indexOf(modelData.track)
                readonly property real left: (modelData.start + surface.delta) * pane.pxPerFrame - pane.scrollX
                z: 3
                x: Math.max(-4, left)
                y: pane.laneTop(row) + Math.round((pane.laneHeight(row) - height) / 2)
                width: Math.max(0, Math.min(viewport.width + 4, left + modelData.length * pane.pxPerFrame) - x)
                height: pane.clipHeight(modelData.kind)
                color: "#4455ebd2"
                border.color: pane.accent
                border.width: 2
            }
        }
        Rectangle {
            objectName: "timelineMarquee"
            visible: surface.boxActive
            z: 5
            x: Math.max(0, surface.boxLeft - pane.scrollX)
            y: Math.max(pane.rulerHeight, surface.boxTop - pane.scrollY)
            width: Math.max(1, Math.min(viewport.width, surface.boxRight - pane.scrollX) - x)
            height: Math.max(1, Math.min(viewport.height, surface.boxBottom - pane.scrollY) - y)
            color: "#3055ebd2"
            border.color: pane.accent
            border.width: 1
        }
        Rectangle {
            z: 6
            visible: surface.boxActive
            x: Math.max(0, Math.min(viewport.width - width, surface.mouseX + 12))
            y: Math.max(pane.rulerHeight, Math.min(viewport.height - height, surface.mouseY + 12))
            width: boxCount.implicitWidth + 16
            height: boxCount.implicitHeight + 8
            radius: 4
            color: "#ec0e2022"
            Text {
                id: boxCount
                anchors.centerIn: parent
                text: "已选 " + pane.highlighted.size + " 个片段"
                color: pane.accent
                font.pixelSize: Math.round(pane.em * 0.9)
            }
        }
        Rectangle {
            id: guide
            objectName: "timelineGuide"
            z: snapped ? 5 : 4
            visible: surface.moving || dropTarget.over || (surface.containsMouse && !studio.playing
                     && !surface.pressed && !editMenu.visible && Math.abs(x - pane.headX) > 2)
            readonly property bool dropping: dropTarget.over
            readonly property bool snapped: dropping ? !!dropTarget.snap : !!surface.snap
            readonly property int at: dropping ? dropTarget.targetFrame
                                      : surface.snap ? surface.snap.at
                                      : surface.moving ? surface.previewFrame : pane.frameAt(surface.mouseX)
            readonly property int row: pane.lanes.indexOf(dropTarget.track)
            x: Math.round(at * pane.pxPerFrame - pane.scrollX)
            y: dropping && !snapped && row >= 0 ? Math.max(pane.rulerHeight, pane.laneTop(row)) : pane.rulerHeight - 5
            width: surface.moving || dropping ? 2 : 1
            height: (dropping && !snapped && row >= 0 ? pane.laneTop(row + 1)
                     : pane.laneTop(pane.lanes.length)) - y
            color: (dropping && !dropTarget.allowed) || (surface.moving && !surface.allowed) ? "#ff908e"
                   : snapped ? pane.markerColor
                   : pane.blade || dropping || surface.moving ? pane.accent : "#66ffffff"
        }
        Rectangle {
            z: 6
            x: Math.max(0, Math.min(viewport.width - width, guide.x + 8))
            y: Math.round((pane.rulerHeight - height) / 2)
            width: hintLabel.implicitWidth + 14
            height: hintLabel.implicitHeight + 6
            radius: 4
            color: "#ed07090b"
            visible: surface.moving || dropTarget.over
                     || (pane.blade && !!surface.underPointer && guide.visible)
            Text {
                id: hintLabel
                anchors.centerIn: parent
                text: !pane.lanes.length ? "请先点击「＋ 轨道」"
                      : (dropTarget.over && !dropTarget.track) || (surface.moving && !surface.targetTrack) ? "请拖到轨道内"
                      : (dropTarget.over && !dropTarget.allowed) || (surface.moving && !surface.allowed) ? "轨道已锁定"
                      : surface.mode === "group" ? "移动 " + pane.selected.size + " 个片段   " + (surface.delta > 0 ? "+" : "") + surface.delta + " 帧"
                      : (surface.moving ? studio.trackLabel(surface.targetTrack) + "  " : "") + (guide.snapped ? "吸附  " : "")
                        + pane.timecode(guide.at) + (surface.moving && surface.mode !== "move"
                        ? "   " + surface.previewLength + " 帧" : "")
                color: guide.snapped ? pane.markerColor : "#e8e9eb"
                font.pixelSize: Math.round(pane.em * 0.9)
            }
        }

        MouseArea {
            id: surface
            objectName: "timelineSurface"
            anchors.fill: parent
            z: 7
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            preventStealing: true

            property string mode: ""
            property string clipId: ""
            property string track: ""
            property real originX: 0
            property real originY: 0
            property real originScroll: 0
            property real originScrollY: 0
            property int start: 0
            property int length: 0
            property int rawDelta: 0
            property bool moving: false
            property bool altHeld: false
            property bool boxActive: false
            property bool toggleSelection: false
            property bool extendSelection: false
            readonly property real boxLeft: Math.min(originX + originScroll, mouseX + pane.scrollX)
            readonly property real boxRight: Math.max(originX + originScroll, mouseX + pane.scrollX)
            readonly property real boxTop: Math.min(originY + originScrollY, Math.max(pane.rulerHeight, mouseY) + pane.scrollY)
            readonly property real boxBottom: Math.max(originY + originScrollY, Math.max(pane.rulerHeight, mouseY) + pane.scrollY)
            readonly property var groupClips: mode === "group" ? studio.clips.filter(c => pane.selected.has(c.id)) : []

            function intersections() {
                const next = toggleSelection || extendSelection ? new Set(pane.selected) : new Set()
                const scale = pane.pxPerFrame
                const left = boxLeft, right = boxRight, top = boxTop, bottom = boxBottom
                const rows = new Map()
                const tracks = studio.tracks
                for (let i = 0; i < pane.lanes.length; ++i) {
                    const lane = pane.lanes[i]
                    if (tracks[lane]?.locked) continue
                    const y = pane.rulerHeight + pane.rowOffsets[i]
                    const h = pane.rowOffsets[i + 1] - pane.rowOffsets[i]
                    if (y <= bottom && y + h >= top) rows.set(lane, { y, h })
                }
                // Use content coordinates and all clips, including offscreen pages and tiny segments.
                for (const c of studio.clips) {
                    const row = rows.get(c.track)
                    if (!row || c.kind === "gap") continue
                    const x = Math.round(c.start * scale)
                    if (x > right || Math.max(x + 1, Math.round((c.start + c.length) * scale)) < left) continue
                    const h = pane.clipHeight(c.kind)
                    const y = row.y + Math.round((row.h - h) / 2)
                    if (y > bottom || y + h < top) continue
                    if (toggleSelection && next.has(c.id)) next.delete(c.id)
                    else next.add(c.id)
                }
                return next
            }
            readonly property string targetTrack: {
                if (!moving || mode !== "move") return track
                const row = pane.laneAt(mouseY)
                return row === track || (mouseX >= 0 && mouseX < width) ? row : ""
            }
            readonly property bool allowed: !!targetTrack && !studio.busy
                                            && !pane.locked(track) && !pane.locked(targetTrack)
            readonly property var snap: {
                // A purely vertical transfer keeps its exact frame, even next to a snap point.
                if (!moving || !allowed || !pane.snapping || altHeld || (mode === "move" && !rawDelta))
                    return null
                const edge = start + rawDelta + (mode === "right" ? length : 0)
                return pane.nearestSnap(edge, mode === "move" || mode === "group" ? length : 0,
                                        mode === "right" ? start + 1 : 0,
                                        mode === "left" ? start + length - 1 : Infinity)
            }
            readonly property int delta: rawDelta + (snap?.offset ?? 0)
            readonly property var underPointer: containsMouse ? pane.hit(mouseX, mouseY) : null
            readonly property int previewStart: mode === "right" ? start : start + delta
            readonly property int previewLength: mode === "left" ? length - delta
                                                 : mode === "right" ? length + delta : length
            readonly property int previewFrame: mode === "right" ? start + length + delta : previewStart
            cursorShape: Qt.ArrowCursor

            function edgeAt(clip, x) {
                const edge = Math.min(7, clip.length * pane.pxPerFrame * 0.24)
                const offset = x + pane.scrollX - clip.start * pane.pxPerFrame
                if (offset < edge)
                    return "left"
                if (offset > clip.length * pane.pxPerFrame - edge)
                    return "right"
                return "move"
            }

            function reset() {
                boxActive = false
                toggleSelection = extendSelection = false
                moving = false
                mode = ""
                clipId = ""
                track = ""
                rawDelta = 0
                altHeld = false
            }

            function scrub(x, insideClip) {
                let f = Math.min(pane.duration, pane.frameAt(x))
                if (insideClip)
                    f = Math.max(start, Math.min(start + length - 1, f))
                if (f !== pane.currentFrame || studio.playing)
                    studio.seek(f)
            }

            function updateGesture(x) {
                if (!mode)
                    return
                if (mode === "box") {
                    if (Math.abs(x - originX) >= 4 || Math.abs(mouseY - originY) >= 4) boxActive = true
                    return
                }
                if (mode === "pan") {
                    pane.setScroll(originScroll + originX - x)
                    pane.setVerticalScroll(originScrollY + originY - mouseY)
                    return
                }
                if (mode === "seek") {
                    scrub(x)
                    return
                }
                const distance = x - originX + pane.scrollX - originScroll
                if (!moving && Math.abs(distance) < 3 && (mode !== "move" || Math.abs(mouseY - originY) < 3))
                    return
                moving = true
                const d = Math.round(distance / pane.pxPerFrame)
                // Only constrain the preview rectangle. The model validates
                // source limits, anchors, and the final magnetic insertion.
                if (mode === "left")
                    rawDelta = Math.min(length - 1, d)
                else if (mode === "right")
                    rawDelta = Math.max(1 - length, d)
                else
                    rawDelta = Math.max(-start, d)
            }

            Keys.onShortcutOverride: event => {
                if (event.key === Qt.Key_Escape && mode) event.accepted = true
            }
            Keys.onPressed: function(event) {
                if (!pressed && pane.tool === "select" && event.matches(StandardKey.SelectAll)) {
                    studio.selectClips(studio.clips.map(c => c.id))
                    event.accepted = true
                }
                if (pressed && event.key === Qt.Key_Alt)
                    altHeld = true
            }
            Keys.onReleased: function(event) {
                if (event.key === Qt.Key_Alt)
                    altHeld = false
            }
            Keys.onEscapePressed: function(event) {
                if (mode)
                    reset()
                else if (pane.tool !== "select")
                    pane.tool = "select"
                else
                    studio.select("")
                event.accepted = true
            }
            onCanceled: reset()
            onPressed: function(mouse) {
                forceActiveFocus(Qt.MouseFocusReason)
                reset()
                altHeld = !!(mouse.modifiers & Qt.AltModifier)
                originX = mouse.x
                originY = mouse.y
                originScroll = pane.scrollX
                originScrollY = pane.scrollY
                if (mouse.button === Qt.MiddleButton || (mouse.button === Qt.LeftButton && pane.tool === "hand")) {
                    mode = "pan"
                    return
                }
                if (mouse.button === Qt.LeftButton && pane.tool === "zoom") {
                    pane.zoomTo(pane.pxPerFrame * (altHeld ? 1 / 1.4 : 1.4), mouse.x)
                    return
                }

                const lane = pane.laneAt(mouse.y)
                if (lane && !studio.busy) studio.selectTrack(lane)
                const c = pane.hit(mouse.x, mouse.y)
                if (mouse.button === Qt.RightButton) {
                    editMenu.hasClip = !!c
                    const at = (mouse.x + pane.scrollX) / pane.pxPerFrame
                    const stack = c ? pane.segments.all.filter(item => item.track === lane &&
                        at >= item.start && at < item.start + item.length) : []
                    const index = stack.findIndex(item => item.id === c?.id)
                    editMenu.alternate = stack.length > 1 ? stack[(index + 1) % stack.length].id : ""
                    if (c) {
                        if (!pane.selected.has(c.id)) studio.select(c.id)
                        start = c.start
                        length = c.length
                    }
                    scrub(mouse.x, !!c)
                    editMenu.popup(mouse.x, mouse.y)
                    return
                }
                const onHead = mouse.y <= pane.rulerHeight + 6 && Math.abs(mouse.x - pane.headX) <= 7
                if (pane.tool === "select" && !studio.busy && !onHead && mouse.y >= pane.rulerHeight) {
                    toggleSelection = !!(mouse.modifiers & Qt.ControlModifier)
                    extendSelection = !!(mouse.modifiers & Qt.ShiftModifier)
                    if (!c) {
                        studio.pause()
                        mode = "box"
                        return
                    }
                    if (toggleSelection || extendSelection) {
                        if (pane.locked(c.track)) return
                        const next = new Set(pane.selected)
                        if (toggleSelection && next.has(c.id)) next.delete(c.id)
                        else next.add(c.id)
                        studio.selectClips(Array.from(next))
                        return
                    }
                    if (pane.multi && pane.selected.has(c.id)) {
                        studio.pause()
                        clipId = c.id
                        track = c.track
                        mode = "group"
                        let first = c.start, last = c.start + c.length
                        for (const item of groupClips) {
                            first = Math.min(first, item.start)
                            last = Math.max(last, item.start + item.length)
                        }
                        start = first
                        length = last - first
                        return
                    }
                }
                if (!c || onHead) {
                    if (!c && mouse.y > pane.rulerHeight + 6 && !studio.busy) studio.select("")
                    mode = "seek"
                    scrub(mouse.x)
                    return
                }

                clipId = c.id
                track = c.track
                start = c.start
                length = c.length
                const operation = edgeAt(c, mouse.x)
                studio.select(clipId)
                if (pane.locked(track) || studio.busy) {
                    mode = "seek"
                    scrub(mouse.x)
                } else if (pane.blade) {
                    scrub(mouse.x)
                    if (pane.canSplit)
                        studio.split()
                    reset()
                } else {
                    mode = operation
                }
            }
            onPositionChanged: function(mouse) {
                if (pressed) {
                    altHeld = !!(mouse.modifiers & Qt.AltModifier)
                    updateGesture(mouse.x)
                }
            }
            onReleased: function(mouse) {
                if (!mode)
                    return
                altHeld = !!(mouse.modifiers & Qt.AltModifier)
                updateGesture(mouse.x)
                if (mode === "box") {
                    const ids = boxActive ? Array.from(intersections()) : null
                    const modified = toggleSelection || extendSelection
                    reset()
                    if (ids) studio.selectClips(ids)
                    else if (!modified) {
                        studio.select("")
                        scrub(mouse.x)
                    }
                    return
                }
                const operation = mode
                const id = clipId
                const d = delta
                const target = previewStart
                const bypass = altHeld
                const dragged = moving
                const destination = targetTrack
                const transfer = operation === "move" && destination !== track
                const canCommit = id && allowed
                reset()
                if (operation === "seek" || operation === "pan")
                    return
                if (operation === "group") {
                    if (!dragged) {
                        studio.select(id)
                        scrub(mouse.x)
                    } else if (canCommit && d) {
                        if (!pane.manualScale) pane.manualScale = pane.pxPerFrame
                        studio.moveSelection(d)
                    }
                    return
                }
                if (!dragged) {
                    scrub(mouse.x, true)
                    return
                }
                if (canCommit && (d !== 0 || transfer)) {
                    if ((!pane.snapping || bypass) && !pane.manualScale)
                        pane.manualScale = pane.pxPerFrame
                    if (transfer)
                        studio.moveToTrack(id, destination, target)
                    else if (operation === "move")
                        studio.moveClip(id, target, bypass)
                    else
                        studio.trimClip(id, operation === "left" ? d : 0, operation === "right" ? d : 0, false, bypass)
                }
            }
            onWheel: function(wheel) {
                wheel.accepted = true
                if (pressed)
                    return
                if (wheel.modifiers & Qt.ControlModifier) {
                    const ticks = wheel.angleDelta.y || wheel.angleDelta.x
                    pane.zoomTo(pane.pxPerFrame * Math.pow(1.4, ticks / 120), wheel.x)
                } else if (pane.maxVerticalScroll > 0 && wheel.y >= pane.rulerHeight
                           && !(wheel.modifiers & Qt.ShiftModifier) && !wheel.angleDelta.x && !wheel.pixelDelta.x) {
                    pane.setVerticalScroll(pane.scrollY - (wheel.pixelDelta.y || wheel.angleDelta.y / 2))
                } else {
                    const offset = wheel.pixelDelta.x || wheel.pixelDelta.y
                                   || wheel.angleDelta.x || wheel.angleDelta.y
                    pane.setScroll(pane.scrollX - offset)
                }
            }

            Menu {
                id: editMenu
                objectName: "timelineContextMenu"
                property bool hasClip: false
                property string alternate: ""
                width: Math.max(232, Math.round(17 * pane.em))
                palette.window: "#27292f"
                palette.button: "#27292f"
                palette.buttonText: "#e8e9eb"
                palette.windowText: "#e8e9eb"
                palette.text: "#e8e9eb"
                palette.highlight: "#20413e"
                palette.highlightedText: pane.accent
                EditItem {
                    objectName: "timelineCycleClip"
                    text: "切换同轨重叠片段"
                    glyph: "layers"
                    visible: !!editMenu.alternate
                    height: visible ? implicitHeight : 0
                    onTriggered: studio.select(editMenu.alternate)
                }
                EditItem {
                    text: "在此分割"
                    glyph: "split"
                    shortcutHint: "Ctrl+B / Ctrl+K"
                    enabled: editMenu.hasClip && pane.canSplit
                    onTriggered: studio.split()
                }
                EditItem {
                    text: "剪掉左侧"
                    glyph: "trimLeft"
                    shortcutHint: "Q"
                    enabled: editMenu.hasClip && pane.canSplit
                    onTriggered: studio.trimAtPlayhead(true)
                }
                EditItem {
                    text: "剪掉右侧"
                    glyph: "trimRight"
                    shortcutHint: "W"
                    enabled: editMenu.hasClip && pane.canSplit
                    onTriggered: studio.trimAtPlayhead(false)
                }
                EditItem {
                    text: "复制片段"
                    glyph: "copy"
                    shortcutHint: "Ctrl+D"
                    enabled: editMenu.hasClip && pane.editable
                    onTriggered: studio.duplicate()
                }
                EditItem {
                    text: pane.multi ? "删除所选 " + pane.selected.size + " 个片段" : "删除片段"
                    glyph: "delete"
                    shortcutHint: "Delete"
                    enabled: editMenu.hasClip && pane.canRemove
                    onTriggered: studio.remove()
                }
                MenuSeparator { visible: editMenu.hasClip; height: editMenu.hasClip ? 9 : 0 }
                EditItem {
                    text: "变速"
                    glyph: "speed"
                    enabled: editMenu.hasClip && pane.canRetime
                    onTriggered: pane.speedRequested()
                }
                EditItem {
                    text: "倒放视频和原声"
                    glyph: "reverse"
                    enabled: editMenu.hasClip && pane.videoClip
                    onTriggered: studio.reverseClip()
                }
                EditItem {
                    text: "定格画面"
                    glyph: "freeze"
                    enabled: editMenu.hasClip && pane.canFreeze
                    onTriggered: studio.freezeFrame()
                }
                EditItem {
                    text: pane.mirrored ? "取消水平镜像" : "水平镜像"
                    glyph: "mirror"
                    enabled: editMenu.hasClip && pane.visualClip
                    onTriggered: studio.toggleMirror()
                }
                MenuSeparator { visible: editMenu.hasClip; height: editMenu.hasClip ? 9 : 0 }
                EditItem {
                    clipOnly: false
                    text: "在此添加标记"
                    glyph: "marker"
                    shortcutHint: "M"
                    enabled: pane.duration > 0 && !studio.busy
                    onTriggered: studio.addMarker()
                }
                EditItem {
                    clipOnly: false
                    text: "添加字幕"
                    glyph: "text"
                    enabled: !!studio.activeTrack && !pane.locked(studio.activeTrack) && !studio.busy
                    onTriggered: pane.captionRequested()
                }
                EditItem {
                    clipOnly: false
                    text: pane.snapping ? "关闭吸附" : "开启吸附"
                    glyph: "snap"
                    shortcutHint: "S"
                    enabled: !studio.busy
                    onTriggered: studio.toggleSnapping()
                }
                EditItem {
                    clipOnly: false
                    text: "适配全部片段"
                    glyph: "fit"
                    shortcutHint: "Shift+Z"
                    onTriggered: pane.fit()
                }
            }
        }

        DropArea {
            id: dropTarget
            anchors.fill: parent
            z: 8
            property bool over: false
            property real posX: 0
            property real posY: 0
            readonly property string track: pane.laneAt(posY)
            readonly property bool allowed: !!track && !studio.busy && !pane.locked(track)
            readonly property int rawFrame: pane.frameAt(posX)
            readonly property var snap: over && allowed && pane.snapping
                                       ? pane.nearestSnap(rawFrame, 0, 0, Infinity) : null
            readonly property int targetFrame: snap?.at ?? rawFrame

            function updatePosition(event) {
                posX = event.x
                posY = event.y
            }

            function assetKey(source) {
                return source?.assetKey || ""
            }

            onEntered: function(drag) {
                over = !studio.busy && (drag.hasUrls || !!assetKey(drag.source))
                drag.accepted = over
                if (over)
                    updatePosition(drag)
            }
            onPositionChanged: function(drag) {
                updatePosition(drag)
            }
            onExited: over = false
            onDropped: function(drop) {
                updatePosition(drop)
                const frame = targetFrame
                over = false
                if (!allowed) {
                    drop.accepted = false
                    return
                }
                const asset = assetKey(drop.source)
                studio.selectTrack(track)
                if (!pane.snapping && !pane.manualScale) pane.manualScale = pane.pxPerFrame
                if (asset) {
                    drop.acceptProposedAction()
                    studio.addAsset(asset, track, frame)
                } else if (drop.hasUrls) {
                    drop.acceptProposedAction()
                    studio.dropFiles(drop.urls, track, frame)
                } else {
                    drop.accepted = false
                }
            }
        }

        Timer {
            // Keep distant tracks reachable during both clip and media-bin drags.
            readonly property real py: dropTarget.over ? dropTarget.posY : surface.mouseY
            readonly property int direction: !surface.boxActive && (py < pane.rulerHeight || py >= viewport.height) ? 0
                                             : py < pane.rulerHeight + 8 ? -1 : py > viewport.height - 8 ? 1 : 0
            interval: 35
            repeat: true
            running: (dropTarget.over || surface.boxActive || surface.moving && surface.mode === "move")
                     && (direction < 0 ? pane.scrollY > 0 : direction > 0 && pane.scrollY < pane.maxVerticalScroll)
            onTriggered: pane.setVerticalScroll(pane.scrollY + 5 * direction)
        }

        Timer {
            id: edgeScroll
            readonly property real px: dropTarget.over ? dropTarget.posX : surface.mouseX
            readonly property real velocity: px < 20 ? Math.max(-32, px - 20)
                                             : px > viewport.width - 20 ? Math.min(32, px + 20 - viewport.width) : 0
            interval: 20
            repeat: true
            running: (surface.moving || surface.boxActive || surface.mode === "seek" || dropTarget.over)
                     && (velocity < 0 ? pane.scrollX > 0 : velocity > 0 && pane.scrollX < pane.maxScroll)
            onTriggered: {
                pane.setScroll(pane.scrollX + velocity)
                if (!dropTarget.over)
                    surface.updateGesture(px)
            }
        }
    }

    Slider {
        id: verticalScroll
        objectName: "timelineVerticalScroll"
        anchors.right: parent.right
        y: toolbar.height + pane.rulerHeight
        width: 10
        height: pane.rowsHeight
        visible: pane.maxVerticalScroll > 0
        orientation: Qt.Vertical
        padding: 0
        from: pane.maxVerticalScroll
        to: 0
        value: pane.scrollY
        onMoved: pane.setVerticalScroll(value)
        Accessible.name: "垂直滚动轨道"
        background: Rectangle {
            anchors.fill: parent
            color: "#131519"
        }
        handle: Rectangle {
            y: verticalScroll.visualPosition * (verticalScroll.height - height)
            anchors.horizontalCenter: parent.horizontalCenter
            height: Math.max(24, verticalScroll.height * verticalScroll.height / Math.max(1, pane.contentHeight))
            width: 6
            radius: 3
            color: verticalScroll.pressed || verticalScroll.visualFocus ? "#838990" : "#626770"
        }
    }

    Slider {
        id: scrollbar
        x: pane.labelWidth
        anchors.bottom: parent.bottom
        width: viewport.width
        height: 10
        visible: pane.maxScroll > 0.01
        padding: 0
        leftPadding: 0
        rightPadding: 0
        from: 0
        to: pane.maxScroll
        value: pane.scrollX
        onMoved: pane.setScroll(value)
        Accessible.name: "水平滚动时间线"
        background: Rectangle {
            anchors.fill: parent
            color: "#131519"
        }
        handle: Rectangle {
            x: scrollbar.visualPosition * (scrollbar.width - width)
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(24, scrollbar.width * (scrollbar.width / Math.max(1, pane.extent)))
            height: 6
            radius: 3
            color: scrollbar.pressed || scrollbar.visualFocus ? "#838990" : "#474b52"
        }
    }
}
