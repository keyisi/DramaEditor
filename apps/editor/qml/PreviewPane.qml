pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Drama.Studio 1.0

Rectangle {
    id: pane
    objectName: "previewWorkspace"
    color: expanded ? "#0d0e10" : "#1a1c20"
    radius: 5
    clip: true
    property bool expanded: false
    property real uiScale: 1
    readonly property real em: Math.min(16, Math.max(12, width * uiScale * 0.01936))
    readonly property bool hasMedia: studio.monitorFrames > 0
    readonly property bool narrow: width < 530
    readonly property bool sourceView: studio.sourceId.length > 0
    readonly property int markFrom: sourceView ? studio.sourceIn : studio.timelineIn
    readonly property int markTo: sourceView ? studio.sourceOut : studio.timelineOut
    readonly property bool ranged: sourceView ? markFrom > 0 || markTo < studio.monitorFrames : studio.hasTimelineRange
    signal snapshotRequested()
    signal expandRequested()
    signal importRequested()

    component TransportButton: StudioButton {
        width: Math.round(pane.em * (pane.narrow ? 2.12 : 2.7))
        height: parent.height
        iconSize: Math.round(1.35 * pane.em)
        enabled: pane.hasMedia
        anchors.verticalCenter: parent.verticalCenter
    }

    Item {
        id: monitor
        anchors.fill: parent
        anchors.leftMargin: Math.round(pane.em * 0.75)
        anchors.rightMargin: anchors.leftMargin
        anchors.topMargin: Math.round(pane.em * 0.9)
        anchors.bottomMargin: 5

        Rectangle {
            id: screen
            objectName: "monitorSurface"
            anchors.top: parent.top
            anchors.bottom: clock.top
            width: parent.width
            color: "#0c0d10"
            clip: true

            StudioCanvas {
                anchors.fill: parent
                visible: pane.hasMedia
                picture: studio.picture
            }
            Column {
                anchors.centerIn: parent
                spacing: 12
                visible: !pane.hasMedia
                Glyph {
                    name: "film"
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: "#60666d"
                    width: 42
                    height: 42
                }
                StudioButton {
                    text: "导入素材"
                    glyph: "plus"
                    soft: true
                    enabled: !studio.busy
                    onClicked: pane.importRequested()
                }
            }
            MouseArea {
                anchors.fill: parent
                visible: pane.hasMedia
                onClicked: studio.togglePlay()
                onDoubleClicked: pane.expandRequested()
            }
            Rectangle {
                visible: pane.sourceView
                x: 8
                y: 8
                radius: 5
                color: "#ca15181d"
                height: 32
                width: Math.min(screen.width - 16, returnButton.width + sourceName.implicitWidth + 22)
                StudioButton {
                    id: returnButton
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: "left"
                    text: "时间线"
                    hint: "返回项目预览 (Esc)"
                    active: true
                    onClicked: studio.backToProject()
                }
                Text {
                    id: sourceName
                    anchors.left: returnButton.right
                    anchors.leftMargin: 9
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: 12
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: "#e3e8ec"
                    text: studio.sourceName
                }
            }
            Rectangle {
                visible: pane.sourceView
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                radius: 6
                height: 36
                width: Math.min(parent.width - 8, rangeBar.width + 8)
                color: "#e6181b20"
                Row {
                    id: rangeBar
                    anchors.centerIn: parent
                    spacing: pane.narrow ? 1 : 4
                    StudioButton {
                        objectName: "markInButton"
                        text: "["
                        font.bold: true
                        leftPadding: 5
                        active: studio.sourceIn > 0
                        hint: "标记入点 (I)"
                        onClicked: studio.markSourceIn()
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        color: pane.ranged ? "#55ebd2" : "#e8e9eb"
                        text: studio.timecode(studio.sourceOut - studio.sourceIn)
                        font.family: "Consolas"
                        font.pixelSize: 12
                    }
                    StudioButton {
                        objectName: "markOutButton"
                        text: "]"
                        font.bold: true
                        leftPadding: 5
                        active: studio.sourceOut < studio.monitorFrames
                        hint: "标记出点，包含当前帧 (O)"
                        onClicked: studio.markSourceOut()
                    }
                    StudioButton {
                        glyph: "undo"
                        hint: "清除选段 (Alt+X)"
                        enabled: pane.ranged
                        onClicked: studio.clearSourceRange()
                    }
                    StudioButton {
                        objectName: "appendRangeButton"
                        text: "追加"
                        glyph: "plus"
                        hint: "追加选段并返回项目 (E)"
                        primary: true
                        leftPadding: 7
                        enabled: !studio.busy
                        onClicked: studio.appendSource()
                    }
                }
            }
            DropArea {
                anchors.fill: parent
                onDropped: drop => {
                    if (drop.hasUrls && !studio.busy) {
                        studio.importFiles(drop.urls, "local")
                        drop.acceptProposedAction()
                    } else if (drop.source?.assetKey) {
                        studio.previewAsset(drop.source.assetKey)
                        drop.acceptProposedAction()
                    }
                }
            }
        }

        RowLayout {
            id: clock
            anchors.bottom: controls.top
            width: parent.width
            height: Math.round(pane.em * 2.38)
            spacing: Math.round(pane.em * 0.55)

            Text {
                color: "#55ebd2"
                text: studio.timecode(studio.monitorFrame)
                font.pixelSize: Math.round(pane.em * 0.94)
                font.family: "Consolas"
            }
            Text {
                text: "/ " + studio.timecode(studio.monitorFrames)
                font.family: "Consolas"
                font.pixelSize: Math.round(pane.em * 0.94)
                color: "#a1a6af"
            }
            Slider {
                id: scrub
                objectName: "monitorScrub"
                Layout.fillWidth: true
                Layout.minimumWidth: 35
                padding: 0
                leftPadding: 5
                rightPadding: 5
                from: 0
                to: Math.max(1, studio.monitorFrames)
                value: studio.monitorFrame
                enabled: pane.hasMedia
                stepSize: 1
                live: true
                Accessible.name: "预览进度"
                onMoved: studio.seekMonitor(Math.round(value))
                onPressedChanged: if (pressed) studio.pause()
                background: Rectangle {
                    x: scrub.leftPadding
                    y: (scrub.height - height) / 2
                    width: scrub.availableWidth
                    height: 4
                    radius: 2
                    color: "#73777d"
                    Rectangle {
                        width: parent.width * scrub.visualPosition
                        height: parent.height
                        radius: 2
                        color: "#55ebd2"
                    }
                    Rectangle {
                        visible: pane.ranged
                        x: parent.width * pane.markFrom / scrub.to
                        width: parent.width * (pane.markTo - pane.markFrom) / scrub.to
                        y: -3
                        height: parent.height + 6
                        color: "#447affd8"
                        border.width: 1
                        border.color: "#8effd7"
                        radius: 2
                    }
                }
                handle: Rectangle {
                    x: scrub.leftPadding + scrub.visualPosition * (scrub.availableWidth - width)
                    y: (scrub.height - height) / 2
                    width: scrub.pressed ? 14 : 11
                    height: width
                    radius: width / 2
                    color: scrub.visualFocus ? "#55ebd2" : "#eceff2"
                }
            }
            StudioButton {
                glyph: "camera"
                hint: "保存当前帧为 PNG (Ctrl+Shift+E)"
                objectName: "snapshotButton"
                enabled: pane.hasMedia
                iconSize: Math.round(pane.em * 1.4)
                onClicked: pane.snapshotRequested()
            }
        }

        Item {
            id: controls
            anchors.bottom: parent.bottom
            width: parent.width
            height: Math.round(pane.em * 2.58)
            Row {
                id: marks
                height: parent.height
                spacing: pane.narrow ? 0 : 3
                visible: !pane.sourceView && transport.x >= width + 4
                TransportButton {
                    objectName: "timelineMarkIn"
                    text: "{"
                    font.family: "Consolas"
                    font.pixelSize: Math.round(pane.em * 1.27)
                    leftPadding: 2
                    width: pane.narrow ? 22 : Math.round(pane.em * 2.25)
                    hint: "设置时间线入点 (I)"
                    active: studio.timelineIn > 0
                    onClicked: studio.markIn()
                }
                TransportButton {
                    objectName: "timelineMarkOut"
                    text: "}"
                    font.family: "Consolas"
                    font.pixelSize: Math.round(pane.em * 1.27)
                    leftPadding: 2
                    width: pane.narrow ? 22 : Math.round(pane.em * 2.25)
                    hint: "设置时间线出点，包含当前帧 (O)"
                    active: studio.hasTimelineRange && studio.timelineOut < studio.frames
                    onClicked: studio.markOut()
                }
                TransportButton {
                    visible: studio.hasTimelineRange && transport.x > 108
                    glyph: "close"
                    width: 26
                    hint: "清除时间线选段 (Alt+X)"
                    onClicked: studio.clearRange()
                }
                StudioButton {
                    visible: studio.hasTimelineRange && transport.x > 222
                    text: studio.timecode(studio.timelineOut - studio.timelineIn)
                    font.family: "Consolas"
                    font.pixelSize: 12
                    anchors.verticalCenter: parent.verticalCenter
                    hint: "播放选段 (Shift+空格)"
                    active: true
                    onClicked: studio.playRange()
                }
            }
            Row {
                id: transport
                x: Math.min((parent.width - width) / 2, side.x - width - 5)
                height: parent.height
                spacing: pane.narrow ? 1 : Math.round(pane.em * 0.64)
                TransportButton { glyph: "start"; hint: "回到开头 (Home)"; onClicked: studio.seekMonitor(0) }
                TransportButton { glyph: "back"; hint: "上一帧 (←)"; onClicked: studio.step(-1) }
                TransportButton {
                    objectName: "playButton"
                    glyph: studio.playing ? "pause" : "play"
                    hint: studio.playing ? "暂停 (空格)" : "播放 (空格)"
                    width: Math.round(3 * pane.em)
                    iconSize: Math.round(1.69 * pane.em)
                    ink: "#55ebd2"
                    onClicked: studio.togglePlay()
                }
                TransportButton { glyph: "next"; hint: "下一帧 (→)"; onClicked: studio.step(1) }
                TransportButton { glyph: "end"; hint: "跳到结尾 (End)"; onClicked: studio.seekMonitor(studio.monitorFrames) }
            }
            Row {
                id: side
                anchors.right: parent.right
                height: parent.height
                spacing: pane.narrow ? 0 : 3
                StudioButton {
                    id: ratioButton
                    objectName: "canvasRatioButton"
                    text: studio.ratio + " ﹀"
                    anchors.verticalCenter: parent.verticalCenter
                    hint: "项目画幅"
                    enabled: !studio.busy
                    font.pixelSize: Math.round(pane.em * 0.88)
                    leftPadding: 5
                    rightPadding: 5
                    onClicked: ratios.popup(0, -ratios.implicitHeight)
                    Menu {
                        id: ratios
                        width: Math.max(128, Math.round(pane.em * 9))
                        MenuItem {
                            objectName: "sourceRatioItem"
                            text: "原素材比例"
                            onTriggered: studio.setRatio("source")
                        }
                        MenuSeparator {}
                        Repeater {
                            model: ["16:9", "9:16", "1:1", "4:3", "3:4"]
                            delegate: MenuItem {
                                required property string modelData
                                text: modelData
                                checkable: true
                                checked: studio.ratio === modelData
                                onTriggered: studio.setRatio(modelData)
                            }
                        }
                    }
                }
                TransportButton {
                    glyph: pane.expanded ? "exitFit" : "fit"
                    hint: pane.expanded ? "退出全屏 (Esc)" : "全屏预览 (F)"
                    enabled: true
                    onClicked: pane.expandRequested()
                }
                TransportButton {
                    glyph: studio.muted ? "mute" : "volume"
                    active: studio.muted
                    hint: studio.muted ? "恢复监听 (Shift+M)" : "静音监听 (Shift+M)"
                    enabled: true
                    onClicked: studio.toggleMute()
                }
            }
        }
    }
}
