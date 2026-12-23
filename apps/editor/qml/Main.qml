pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: root
    objectName: "studioWindow"
    title: studio.projectName + "  ·  DramaEditor " + Qt.application.version
    readonly property int launchWidth: Math.max(minimumWidth, Math.min(1672, Screen.desktopAvailableWidth - 16))
    width: launchWidth
    height: Math.max(minimumHeight, Math.min(Math.round(launchWidth * 9 / 16), Screen.desktopAvailableHeight - 48))
    minimumWidth: 900
    minimumHeight: 560
    visible: true
    color: "#08090b"
    font.family: "Microsoft YaHei UI"
    font.pixelSize: Math.round(em)
    palette.window: "#22252b"
    palette.base: "#17191e"
    palette.button: "#2d3036"
    palette.windowText: "#e8e9eb"
    palette.text: "#e8e9eb"
    palette.buttonText: "#e8e9eb"
    palette.highlight: "#22524c"
    palette.highlightedText: "#69f8de"
    palette.mid: "#383d44"
    palette.light: "#393e47"
    palette.dark: "#101216"
    palette.placeholderText: "#949ba5"
    palette.toolTipBase: "#30333a"
    palette.toolTipText: "#edf0f3"
    palette.link: "#55ebd2"

    // Preserve the requested zoom when a smaller window temporarily limits the layout.
    property int requestedUiPercent: 100
    readonly property int maxUiPercent: Math.max(100, 10 * Math.floor(Math.min(15,
        width * 10 / minimumWidth, height * 10 / minimumHeight)))
    readonly property int uiPercent: Math.min(requestedUiPercent, maxUiPercent)
    readonly property real uiScale: uiPercent / 100
    readonly property real em: Math.min(16, Math.max(12, width * 0.0091))
    readonly property bool small: desk.width < 1150
    readonly property bool hasClip: !!studio.selection.id
    readonly property bool textEditing: activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit
    readonly property bool modalActive: nameDialog.visible || projectDialog.visible || settings.visible
                                        || exportDialog.visible || help.visible || captionDialog.visible
                                        || deleteDialog.visible || cropDialog.visible || closeDialog.visible || activity.visible
                                        || dialogs.organizing
    property bool expanded: false
    property bool wasMaximized: false
    property bool closeAfterJob: false
    property string mediaGroup: "local"
    property string mediaBin: ""
    property alias browserPane: browser
    property string nameMode: "new"
    property url parentDirectory
    property string toolName: "ffmpeg"

    Item {
        id: desk
        transformOrigin: Item.TopLeft
        scale: root.uiScale
        width: root.width / scale
        height: root.height / scale
    }

    function toggleFullScreen() {
        if (!expanded) {
            wasMaximized = visibility === Window.Maximized
            expanded = true
            showFullScreen()
        } else {
            expanded = false
            if (wasMaximized)
                showMaximized()
            else
                showNormal()
        }
    }

    function chooseProject() {
        if (studio.projects.length === 1)
            studio.openProject(studio.projects[0].id)
        else if (studio.projects.length > 1)
            projectDialog.open()
    }

    function importPicker(group, folder) {
        if (studio.busy)
            return
        studio.pause()
        mediaGroup = group || "local"
        mediaBin = mediaGroup === "local" ? browser.activeBin : ""
        if (folder)
            folderDialog.open()
        else
            filesDialog.open()
    }

    function openCaption() {
        studio.backToProject()
        studio.pause()
        captionField.clear()
        captionDialog.open()
    }

    function askName(mode) {
        nameMode = mode
        if (mode === "rename") {
            projectName.text = studio.projectName
            nameDialog.open()
        } else {
            projectLocation.open()
        }
    }

    function showSettings() {
        studio.pause()
        settings.open()
    }

    function doAction(name) {
        switch (name) {
        case "new": askName("new"); break
        case "freshSample": askName("freshSample"); break
        case "copyProject": askName("copy"); break
        case "open": libraryDialog.open(); break
        case "sample": studio.openSample(); break
        case "rename": askName("rename"); break
        case "import": importPicker("local", false); break
        case "folder": importPicker("local", true); break
        case "save": studio.save(); break
        case "showProject": studio.revealProject(); break
        case "export": studio.pause(); exportDialog.open(); break
        case "still": studio.pause(); screenshotDialog.open(); break
        case "srt": subtitlesDialog.open(); break
        case "importSrt": studio.pause(); dialogs.importSrt.open(); break
        case "undo": studio.undo(); break
        case "redo": studio.redo(); break
        case "copy": studio.duplicate(); break
        case "delete": studio.remove(); break
        case "split": studio.split(); break
        case "trimLeft": studio.trimAtPlayhead(true); break
        case "trimRight": studio.trimAtPlayhead(false); break
        case "marker": studio.addMarker(); break
        case "freeze": studio.freezeFrame(); break
        case "mirror": studio.toggleMirror(); break
        case "reverse": studio.reverseClip(); break
        case "speed": inspector.showTab(2); break
        case "snap": studio.toggleSnapping(); break
        case "selection": timeline.tool = "select"; break
        case "hand": timeline.tool = "hand"; break
        case "zoomTool": timeline.tool = "zoom"; break
        case "blade": timeline.tool = "blade"; break
        case "link": studio.linkAudio(); break
        case "caption": openCaption(); break
        case "crop": cropDialog.open(); break
        case "uiZoomIn": requestedUiPercent = Math.min(maxUiPercent, uiPercent + 10); break
        case "uiZoomOut": requestedUiPercent = Math.max(80, uiPercent - 10); break
        case "uiZoomReset": requestedUiPercent = 100; break
        case "zoomIn": timeline.zoomBy(1); break
        case "zoomOut": timeline.zoomBy(-1); break
        case "fit": timeline.fit(); break
        case "compact": timeline.compact = !timeline.compact; break
        case "list": browser.listMode = !browser.listMode; break
        case "search": browser.findMedia(); break
        case "bin": dialogs.manageBin("", false); break
        case "expand": toggleFullScreen(); break
        case "play": studio.togglePlay(); break
        case "start": studio.seekMonitor(0); break
        case "end": studio.seekMonitor(studio.monitorFrames); break
        case "back": studio.step(-1); break
        case "next": studio.step(1); break
        case "mute": studio.toggleMute(); break
        case "project": studio.backToProject(); break
        case "markIn": studio.markIn(); break
        case "markOut": studio.markOut(); break
        case "clearRange": studio.clearRange(); break
        case "playRange": studio.playRange(); break
        case "appendRange": studio.appendSource(); break
        case "grade": inspector.showTab(4); break
        case "audio": inspector.showTab(1); break
        case "settings": showSettings(); break
        case "help": help.open(); break
        case "cancel":
            if (expanded) toggleFullScreen()
            else if (studio.sourceId) studio.backToProject()
            else if (timeline.tool !== "select") timeline.tool = "select"
            else studio.select("")
            break
        }
    }

    function allowed(name) {
        if (name === "uiZoomIn") return !expanded && uiPercent < maxUiPercent
        if (name === "uiZoomOut") return !expanded && uiPercent > 80
        if (name === "uiZoomReset") return !expanded
        if (!studio.projectPath)
            return ["open", "new", "sample", "freshSample", "settings", "help", "cancel"].includes(name)
        if (["open","new","copyProject","rename","save","import","folder","sample","freshSample","bin"].includes(name))
            return !studio.busy
        if (["export","srt"].includes(name)) return studio.frames > 0 && !studio.busy
        if (name === "undo") return !studio.busy && studio.canUndo
        if (name === "redo") return !studio.busy && studio.canRedo
        if (name === "snap") return !studio.busy
        if (name === "marker") return !studio.busy && studio.frames > 0
        if (name === "mirror") return timeline.visualClip
        if (name === "reverse" || name === "freeze")
            return timeline.editable && studio.selection.kind === "video"
        if (name === "speed") return timeline.editable && ["video","audio"].includes(studio.selection.kind)
        if (name === "split") return !studio.busy && studio.frames > 0
        if (name === "delete") return timeline.canRemove
        if (["copy","link","crop","trimLeft","trimRight"].includes(name))
            return hasClip && !studio.busy && !studio.tracks[studio.selection.track]?.locked
        if (name === "caption" || name === "importSrt") return !studio.busy && !!studio.activeTrack && !studio.tracks[studio.activeTrack]?.locked
        if (name === "appendRange") return !studio.busy && studio.sourceId.length > 0
        if (["markIn", "markOut", "clearRange", "playRange"].includes(name))
            return !studio.busy && studio.monitorFrames > 0
        if (["still","play","start","end","next","back"].includes(name)) return studio.monitorFrames > 0
        return true
    }

    readonly property var menus: [
        ["文件", [["新建项目","new","Ctrl+N"], ["打开素材库","open","Ctrl+O"],
                  ["保存","save","Ctrl+S"], ["另存为新项目","copyProject","Ctrl+Shift+S"],
                  ["导入素材","import","Ctrl+I"], ["导入磁盘文件夹","folder","Ctrl+Shift+I"],
                  ["新建素材文件夹","bin","Ctrl+Shift+N"], ["导入字幕 SRT","importSrt",""],
                  ["打开示例项目","sample",""], ["从原始示例新建","freshSample",""],
                  ["显示项目文件夹","showProject",""], ["导出 MP4","export","Ctrl+E"]]],
        ["编辑", [["撤销","undo","Ctrl+Z"], ["重做","redo","Ctrl+Shift+Z"],
                  ["复制所选片段","copy","Ctrl+D"], ["删除所选片段","delete","Delete"], ["重命名项目","rename","F2"]]],
        ["剪辑", [["选择工具","selection","V"], ["切割工具","blade","B"], ["在播放头处分割","split","Ctrl+B"],
                  ["剪掉左侧","trimLeft","Q"], ["剪掉右侧","trimRight","W"],
                  ["添加时间线标记","marker","M"], ["切换吸附","snap","S"],
                  ["插入定格","freeze","Alt+F"], ["变速","speed","Ctrl+R"],
                  ["水平镜像","mirror","Alt+H"], ["倒放所选视频","reverse","Alt+R"],
                  ["标记入点","markIn","I"], ["标记出点","markOut","O"], ["清除选段","clearRange","Alt+X"],
                  ["追加素材选段","appendRange","E"],
                  ["添加字幕","caption","Ctrl+T"], ["裁剪画面","crop",""], ["分离或合回音频","link",""]]],
        ["视图", [["放大界面","uiZoomIn","Ctrl+="], ["缩小界面","uiZoomOut","Ctrl+-"],
                  ["抓手工具","hand","H"], ["点击缩放工具","zoomTool","Z"],
                  ["重置界面缩放","uiZoomReset","Ctrl+0"],
                  ["全屏预览","expand","F"], ["适配时间线","fit","Shift+Z"], ["放大时间线","zoomIn","+"],
                  ["缩小时间线","zoomOut","-"], ["切换紧凑轨道","compact",""], ["切换素材视图","list",""],
                  ["搜索素材","search","Ctrl+F"]]],
        ["播放", [["播放 / 暂停","play","Space"], ["上一帧","back","Left"], ["下一帧","next","Right"],
                  ["播放选段","playRange","Shift+Space"],
                  ["回到开头","start","Home"], ["跳到结尾","end","End"], ["监听静音","mute","Shift+M"], ["返回时间线","project",""]]],
        ["工具", [["调色面板","grade",""], ["音频面板","audio",""], ["保存当前帧","still","Ctrl+Shift+E"],
                  ["导出字幕 SRT","srt",""], ["项目设置","settings","Ctrl+,"]]],
        ["帮助", [["操作指南与快捷键","help","F1"], ["打开沿海公路示例","sample",""]]]
    ]
    readonly property var shortcuts: {
        const all = [["取消","cancel","Escape"], ["重做","redo","Ctrl+Y"], ["放大","zoomIn","="]]
        all.push(["分割","split","Ctrl+K"], ["切割","blade","C"])
        for (const menu of menus)
            for (const action of menu[1])
                if (action[2]) all.push(action)
        return all
    }

    Instantiator {
        model: root.shortcuts
        delegate: Shortcut {
            required property var modelData
            sequence: modelData[2]
            enabled: !root.textEditing && !root.modalActive && root.allowed(modelData[1])
            onActivated: root.doAction(modelData[1])
        }
    }

    component DarkMenu: Menu {
        id: popup
        transformOrigin: Popup.TopLeft
        scale: root.uiScale
        height: Math.min(implicitHeight, desk.height - bar.height - 6)
        width: Math.round(root.em * 18.8)
        padding: 5
        background: Rectangle {
            color: "#26292f"
            radius: 6
            border.color: "#3a3e46"
        }
    }
    component Choice: MenuItem {
        id: choice
        property string keyText: ""
        implicitHeight: Math.round(2.55 * root.em)
        leftPadding: 10
        rightPadding: 10
        opacity: enabled ? 1 : 0.42
        contentItem: RowLayout {
            Text {
                Layout.fillWidth: true
                text: choice.text
                color: choice.highlighted ? "#70f3db" : "#e6e9ed"
                textFormat: Text.PlainText
                font.pixelSize: root.em
                elide: Text.ElideMiddle
                verticalAlignment: Text.AlignVCenter
            }
            Text { text: choice.keyText; color: "#a8adb6"; font.pixelSize: root.em * 0.9 }
        }
        background: Rectangle { radius: 4; color: choice.highlighted ? "#24433f" : "transparent" }
    }

    Rectangle {
        id: bar
        parent: desk
        objectName: "menuBar"
        width: parent.width
        height: root.expanded ? 0 : Math.round(root.em * 3.25)
        radius: 5
        visible: !root.expanded
        color: "#1a1c20"
        Row {
            id: menuRow
            x: Math.round(root.em * 0.85)
            height: parent.height
            spacing: root.small ? 0 : Math.round(root.em * 0.28)
            Item {
                height: parent.height
                width: Math.round(root.em * (root.small ? 2.45 : 3.2))
                Glyph {
                    name: "film"
                    color: "#55ebd2"
                    width: root.em * 1.98
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Repeater {
                model: root.menus
                delegate: StudioButton {
                    id: menuButton
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData[0]
                    active: menu.visible
                    font.pixelSize: root.em
                    leftPadding: root.small ? 6 : Math.round(root.em * 0.8)
                    onClicked: menu.open()
                    DarkMenu {
                        id: menu
                        y: menuButton.height + 3
                        Repeater {
                            model: menuButton.modelData[1]
                            delegate: Choice {
                                required property var modelData
                                text: modelData[0] + (modelData[1] === "uiZoomReset" ? " (" + root.uiPercent + "%)"
                                    : modelData[1] === "snap" ? (timeline.snapping ? " · 开" : " · 关") : "")
                                keyText: modelData[2]
                                enabled: root.allowed(modelData[1])
                                onTriggered: root.doAction(modelData[1])
                            }
                        }
                    }
                }
            }
        }
        StudioButton {
            id: projectButton
            objectName: "projectButton"
            anchors.centerIn: parent
            width: Math.max(60, Math.min(projectLabel.implicitWidth + 48, bar.width * 0.22, 2 * (bar.width / 2 - menuRow.x - menuRow.width - 6),
                                          2 * (actions.x - bar.width / 2 - 6)))
            font.pixelSize: root.em * 1.15
            font.bold: true
            hint: "项目 · " + studio.projectName
            onClicked: projectMenu.open()
            contentItem: Row {
                spacing: 5
                Text {
                    id: projectLabel
                    width: Math.max(0, parent.width - projectArrow.width - 5)
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideMiddle
                    font: projectButton.font
                    color: projectButton.ink
                    text: studio.projectName
                    textFormat: Text.PlainText
                    anchors.verticalCenter: parent.verticalCenter
                }
                Glyph {
                    id: projectArrow
                    name: "down"
                    width: 13
                    height: 13
                    color: projectButton.ink
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            DarkMenu {
                id: projectMenu
                y: projectButton.height + 3
                x: (projectButton.width - width) / 2
                Choice { text: "重命名项目"; enabled: !studio.busy; onTriggered: root.askName("rename") }
                Choice { text: "打开项目文件夹"; onTriggered: studio.revealProject() }
                Choice { text: "另存为新项目"; enabled: !studio.busy; onTriggered: root.askName("copy") }
                MenuSeparator {}
                Repeater {
                    model: studio.recent
                    delegate: Choice {
                        required property string modelData
                        text: modelData.split(/[\\/]/).pop().replace(/\.dramalib$/i, "")
                        enabled: !studio.busy
                        onTriggered: if (studio.openRecent(modelData)) root.chooseProject()
                    }
                }
            }
        }
        Row {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: Math.round(root.em * 0.85)
            height: parent.height
            spacing: root.small ? 3 : Math.round(root.em * 0.57)
            component Action: StudioButton {
                anchors.verticalCenter: parent.verticalCenter
                iconSize: Math.round(root.em * 1.35)
                font.pixelSize: root.em
                height: Math.round(root.em * 2.24)
            }
            Action { glyph: "undo"; hint: "撤销 (Ctrl+Z)"; enabled: root.allowed("undo"); onClicked: studio.undo() }
            Action { glyph: "redo"; hint: "重做 (Ctrl+Shift+Z)"; enabled: root.allowed("redo"); onClicked: studio.redo() }
            Rectangle { width: 1; height: root.em * 1.4; anchors.verticalCenter: parent.verticalCenter; color: "#393c42" }
            Action {
                objectName: "saveStatus"
                glyph: "save"
                font.pixelSize: Math.round(root.em * 0.91)
                text: !studio.saveTime ? "待保存" : bar.width < 985 ? studio.saveTime : "自动保存 " + studio.saveTime
                hint: studio.projectPath + "  ·  Ctrl+S"
                enabled: !studio.busy
                onClicked: studio.save()
            }
            Action {
                id: notifications
                objectName: "activityButton"
                property bool unread: false
                glyph: "bell"
                hint: "任务与通知"
                visible: bar.width > 980
                active: activity.visible
                onClicked: activity.open()
                Rectangle {
                    visible: notifications.unread && !activity.visible
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 3
                    width: 6
                    height: 6
                    radius: 3
                    color: "#55ebd2"
                }
            }
            Action { glyph: "settings"; objectName: "settingsButton"; hint: "项目设置 (Ctrl+,)"; onClicked: root.showSettings() }
            Action {
                objectName: "exportButton"
                text: "导出"
                glyph: "export"
                primary: true
                leftPadding: Math.round(root.em * 1.14)
                hint: "导出视频 (Ctrl+E)"
                enabled: root.allowed("export")
                onClicked: root.doAction("export")
            }
        }
    }

    ListModel { id: activities }
    Popup {
        id: activity
        objectName: "activityPopup"
        parent: desk
        transformOrigin: Popup.TopLeft
        scale: root.uiScale
        x: Math.max(6, desk.width - width - 12)
        y: bar.height + 5
        width: Math.min(desk.width - 24, 376)
        padding: 14
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: notifications.unread = false
        background: Rectangle { color: "#24272d"; radius: 7; border.color: "#41454c" }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Text { text: "任务与通知"; color: "#e9edf1"; font.pixelSize: 15; font.bold: true }
                Item { Layout.fillWidth: true }
                StudioButton { text: "清空"; visible: activities.count > 0; onClicked: activities.clear() }
                StudioButton { glyph: "close"; hint: "关闭"; onClicked: activity.close() }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: studio.busy
                Text { text: studio.job + "  " + studio.progress + "%"; color: "#55ebd2" }
                ProgressBar { from: 0; to: 100; value: studio.progress; Layout.fillWidth: true }
                StudioButton { text: "取消"; soft: true; onClicked: studio.cancelJob() }
            }
            Text {
                visible: !studio.busy && activities.count === 0
                text: "暂无正在运行的任务或新通知"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: 64
                verticalAlignment: Text.AlignVCenter
                color: "#a6abb4"
            }
            ListView {
                id: records
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, desk.height * 0.43)
                clip: true
                spacing: 6
                visible: activities.count > 0
                ScrollBar.vertical: ScrollBar {}
                model: activities
                delegate: Rectangle {
                    id: record
                    required property string stamp
                    required property string description
                    width: records.width
                    height: detail.implicitHeight + 20
                    color: "#1b1e23"
                    radius: 5
                    Text { x: 10; y: 10; text: record.stamp; font.pixelSize: 12; color: "#8f969f" }
                    Text {
                        id: detail
                        x: 58
                        y: 9
                        width: parent.width - x - 14
                        text: record.description
                        textFormat: Text.PlainText
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                        color: "#e1e5ea"
                    }
                }
            }
            StudioButton {
                text: "打开最近的输出目录"
                visible: !!studio.lastOutput
                soft: true
                glyph: "folder"
                onClicked: studio.revealOutput()
            }
        }
    }

    SplitView {
        id: workspace
        parent: desk
        objectName: "editorWorkspace"
        enabled: !!studio.projectPath
        anchors.top: bar.bottom
        anchors.topMargin: 3
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        visible: !root.expanded
        orientation: Qt.Vertical
        handle: Rectangle {
            implicitHeight: 3
            color: SplitHandle.hovered || SplitHandle.pressed ? "#55ebd2" : "#08090b"
        }
        SplitView {
            id: upper
            objectName: "upperWorkspace"
            SplitView.fillHeight: true
            SplitView.minimumHeight: 260
            handle: Rectangle {
                implicitWidth: 3
                color: SplitHandle.hovered || SplitHandle.pressed ? "#55ebd2" : "#08090b"
            }
            BrowserPane {
                id: browser
                uiScale: root.uiScale
                objectName: "browserWorkspace"
                SplitView.preferredWidth: Math.round(upper.width * 0.30)
                SplitView.minimumWidth: Math.min(300, upper.width * 0.30)
                SplitView.maximumWidth: upper.width * 0.46
                onImportRequested: group => root.importPicker(group, false)
                onFolderRequested: group => root.importPicker(group, true)
                onBinRequested: (name, remove) => dialogs.manageBin(name, remove)
                onOrganizeRequested: asset => dialogs.organize(asset)
                onImportSubtitlesRequested: root.doAction("importSrt")
                onRelinkRequested: (assetId, assetName) => dialogs.relink(assetId, assetName)
                onCaptionRequested: root.openCaption()
                onSampleRequested: studio.loadSamples()
            }
            Item {
                id: viewerArea
                SplitView.fillWidth: true
                SplitView.minimumWidth: 330
                PreviewPane {
                    id: viewer
                    uiScale: expanded ? 1 : root.uiScale
                    parent: root.expanded ? root.contentItem : viewerArea
                    anchors.fill: parent
                    z: root.expanded ? 5 : 0
                    expanded: root.expanded
                    onImportRequested: root.importPicker("local", false)
                    onSnapshotRequested: root.doAction("still")
                    onExpandRequested: root.toggleFullScreen()
                }
            }
            InspectorPane {
                id: inspector
                uiScale: root.uiScale
                objectName: "inspectorWorkspace"
                SplitView.preferredWidth: Math.round(upper.width * 0.23)
                SplitView.minimumWidth: 220
                SplitView.maximumWidth: upper.width * 0.38
            }
        }
        TimelinePane {
            id: timeline
            uiScale: root.uiScale
            onSpeedRequested: inspector.showTab(2)
            objectName: "timelineWorkspace"
            SplitView.preferredHeight: compact ? 216 : Math.round(Math.max(240, Math.min(460, desk.height * 0.39)))
            SplitView.minimumHeight: compact ? 188 : 216
            onCaptionRequested: root.openCaption()
            onCropRequested: cropDialog.open()
            onSettingsRequested: root.showSettings()
            onLinkRequested: studio.linkAudio()
        }
    }

    Rectangle {
        id: recovery
        parent: desk
        objectName: "projectRecovery"
        anchors.fill: workspace
        visible: !studio.projectPath
        color: "#ed101216"
        Column {
            anchors.centerIn: parent
            width: Math.min(540, parent.width - 40)
            spacing: 18
            Glyph {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "folder"
                width: 46
                height: width
                color: "#55ebd2"
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: "暂时无法载入项目"
                font.pixelSize: 22
                font.bold: true
                color: "#edf0f3"
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: studio.status + "\n原项目文件已保留。你可以重新选择素材库，或新建项目继续剪辑。"
                textFormat: Text.PlainText
                font.pixelSize: 14
                lineHeight: 1.5
                wrapMode: Text.Wrap
                color: "#b9bec6"
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                StudioButton {
                    text: "打开示例"
                    objectName: "recoverSample"
                    soft: true
                    onClicked: studio.openSample()
                }
                StudioButton { text: "新建项目"; soft: true; onClicked: root.askName("new") }
                StudioButton {
                    text: "重新选择素材库"
                    glyph: "folder"
                    primary: true
                    onClicked: root.doAction("open")
                }
            }
        }
    }

    StudioDialogs {
        id: dialogs
        anchors.fill: parent
        window: root
    }
    readonly property var nameDialog: dialogs.nameDialog
    readonly property var projectDialog: dialogs.projectDialog
    readonly property var settings: dialogs.settings
    readonly property var exportDialog: dialogs.exportDialog
    readonly property var help: dialogs.help
    readonly property var captionDialog: dialogs.captionDialog
    readonly property var deleteDialog: dialogs.deleteDialog
    readonly property var cropDialog: dialogs.cropDialog
    readonly property var closeDialog: dialogs.closeDialog
    readonly property var projectName: dialogs.projectName
    readonly property var captionField: dialogs.captionField
    readonly property var filesDialog: dialogs.filesDialog
    readonly property var folderDialog: dialogs.folderDialog
    readonly property var libraryDialog: dialogs.libraryDialog
    readonly property var projectLocation: dialogs.projectLocation
    readonly property var screenshotDialog: dialogs.screenshotDialog
    readonly property var subtitlesDialog: dialogs.subtitlesDialog

    Connections {
        target: studio
        function onNotification(message) {
            activities.insert(0, { stamp: Qt.formatTime(new Date(), "HH:mm"), description: message })
            if (activities.count > 40) activities.remove(40)
            notifications.unread = !activity.visible
            notice.text = message
            noticeTimer.restart()
        }
        function onConfirmRemoval(count) {
            deleteDialog.affected = count
            deleteDialog.open()
        }
        function onProjectOpened() {
            noticeTimer.stop()
            activities.clear()
            notifications.unread = false
            timeline.fit()
            browser.showCategory(0)
            browser.libraryTab = 0
            browser.resetFilters()
        }
        function onJobChanged() {
            if (!studio.busy && root.closeAfterJob) Qt.callLater(root.close)
        }
    }

    Rectangle {
        id: statusPopup
        parent: desk
        z: 10
        visible: studio.busy || noticeTimer.running
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        color: "#f423262b"
        border.color: "#3b4249"
        radius: 7
        width: Math.min(desk.width - 60, stateRow.implicitWidth + 32)
        height: Math.max(46, stateRow.implicitHeight + 16)
        RowLayout {
            id: stateRow
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 12
            Text {
                id: notice
                visible: !studio.busy
                Layout.maximumWidth: desk.width - 260
                color: "#ecf2f4"
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.pixelSize: root.em
            }
            Text {
                visible: studio.busy
                text: studio.job + "   " + studio.progress + "%"
                color: "#55ebd2"
                font.pixelSize: root.em
            }
            ProgressBar { visible: studio.busy; from: 0; to: 100; value: studio.progress; Layout.preferredWidth: 170 }
            StudioButton { visible: studio.busy; text: "取消"; soft: true; onClicked: studio.cancelJob() }
            StudioButton {
                visible: !studio.busy && studio.lastOutput.length > 0 && (notice.text.startsWith("导出完成")
                         || notice.text.startsWith("已导出") || notice.text.startsWith("已保存当前画面"))
                text: "打开文件夹"
                active: true
                onClicked: studio.revealOutput()
            }
            StudioButton {
                objectName: "dismissNotice"
                visible: !studio.busy
                glyph: "close"
                hint: "关闭提示"
                onClicked: noticeTimer.stop()
            }
        }
    }
    Timer { id: noticeTimer; interval: 4300 }
    onClosing: close => {
        if (studio.busy) {
            close.accepted = false
            closeDialog.open()
        }
    }
}
