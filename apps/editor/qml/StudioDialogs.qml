pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as NativeDialogs

Item {
    id: ui
    required property var window
    property alias nameDialog: nameDialog
    property alias projectDialog: projectDialog
    property alias settings: settings
    property alias exportDialog: exportDialog
    property alias help: help
    property alias captionDialog: captionDialog
    property alias deleteDialog: deleteDialog
    property alias cropDialog: cropDialog
    property alias closeDialog: closeDialog
    property alias projectName: projectName
    property alias captionField: captionField
    property alias filesDialog: filesDialog
    property alias folderDialog: folderDialog
    property alias libraryDialog: libraryDialog
    property alias projectLocation: projectLocation
    property alias screenshotDialog: screenshotDialog
    property alias subtitlesDialog: subtitlesDialog
    property alias importSrt: importSrt
    readonly property bool organizing: binDialog.visible || notesDialog.visible || reanchorDialog.visible || trackRemoval.visible

    function manageBin(previous, remove) {
        studio.pause()
        binDialog.previous = previous
        binDialog.removing = remove
        binName.text = previous
        binError.text = ""
        binDialog.open()
    }

    function organize(asset) {
        studio.pause()
        notesDialog.asset = asset
        assetBin.currentIndex = Math.max(0, studio.bins.indexOf(asset.bin) + 1)
        keywords.text = asset.keywords.join("，")
        favorite.checked = asset.favorite
        notesError.text = ""
        notesDialog.open()
    }

    function relink(id, name) {
        studio.pause()
        replacementDialog.assetId = id
        replacementDialog.title = "重新链接此项目中使用 “" + name + "” 的所有片段"
        replacementDialog.open()
    }

    component Sheet: Dialog {
        id: sheet
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, ui.width - 40)
        padding: 20
        topPadding: 12
        background: Rectangle { color: "#202329"; radius: 9; border.color: "#3b4047" }
        header: Item {
            implicitHeight: 51
            Text {
                x: 20
                anchors.verticalCenter: parent.verticalCenter
                color: "#f5f6f7"
                font.pixelSize: 16
                font.bold: true
                text: sheet.title
            }
            StudioButton {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                glyph: "close"
                hint: "关闭"
                onClicked: sheet.close()
            }
            Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: "#15181c" }
        }
    }
    component BodyText: Text {
        color: "#c7ccd3"
        font.pixelSize: 13
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    component Entry: TextField {
        id: field
        Layout.fillWidth: true
        font.pixelSize: 14
        selectByMouse: true
        color: "#edf0f3"
        padding: 10
        background: Rectangle {
            radius: 5
            color: "#15181c"
            border.color: field.activeFocus ? "#55ebd2" : "#42474e"
        }
    }
    component ChoiceStrip: RowLayout {
        id: strip
        property var options
        property int selected: 0
        property bool controlled: false
        signal chosen(int index)
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: strip.options
            delegate: StudioButton {
                required property int index
                required property string modelData
                objectName: strip.objectName ? strip.objectName + "_" + index : ""
                Layout.fillWidth: true
                text: modelData
                soft: true
                active: strip.selected === index
                onClicked: {
                    if (!strip.controlled) strip.selected = index
                    strip.chosen(index)
                }
            }
        }
    }
    component ConfirmButtons: RowLayout {
        id: buttons
        property string acceptText: "确定"
        property bool ready: true
        signal accepted()
        signal canceled()
        Layout.fillWidth: true
        Layout.topMargin: 8
        spacing: 10
        Item { Layout.fillWidth: true }
        StudioButton { text: "取消"; soft: true; onClicked: buttons.canceled() }
        StudioButton {
            text: buttons.acceptText
            primary: true
            enabled: buttons.ready
            leftPadding: 20
            rightPadding: 20
            onClicked: buttons.accepted()
        }
    }

    Sheet {
        id: binDialog
        objectName: "binDialog"
        property string previous: ""
        property bool removing: false
        title: removing ? "移除素材文件夹" : previous ? "重命名文件夹" : "新建文件夹"
        function apply() {
            const name = removing ? "" : binName.text.trim()
            if (!removing && !name) return
            if (!studio.editBin(previous, name)) {
                binError.text = studio.status
                return
            }
            ui.window.browserPane.openBin(name)
            close()
        }
        onOpened: if (!removing) { binName.forceActiveFocus(); binName.selectAll() }
        contentItem: ColumnLayout {
            spacing: 10
            BodyText {
                text: binDialog.removing
                    ? "移除“" + binDialog.previous + "”后，素材仍在项目中。时间线、收藏和磁盘文件都会保留。"
                    : "文件夹用于整理当前项目的素材，不会改变磁盘上的文件位置。"
            }
            Entry {
                id: binName
                objectName: "binName"
                visible: !binDialog.removing
                placeholderText: "输入文件夹名称"
                maximumLength: 48
                onAccepted: binDialog.apply()
            }
            BodyText { id: binError; visible: !!text; color: "#ffa89d" }
            ConfirmButtons {
                acceptText: binDialog.removing ? "移除" : binDialog.previous ? "保存" : "新建"
                ready: !studio.busy && (binDialog.removing || !!binName.text.trim())
                onAccepted: binDialog.apply()
                onCanceled: binDialog.close()
            }
        }
    }

    Sheet {
        id: notesDialog
        objectName: "assetNotesDialog"
        property var asset: ({})
        title: "整理素材"
        function apply() {
            const folder = assetBin.currentIndex > 0 ? assetBin.currentText : ""
            if (!studio.organizeAsset(asset.id, folder, keywords.text, favorite.checked)) {
                notesError.text = studio.status
                return
            }
            close()
        }
        onOpened: keywords.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 9
            BodyText { text: notesDialog.asset.name || ""; font.bold: true; color: "#edf0f3" }
            BodyText { text: "项目内的文件夹" }
            ComboBox {
                id: assetBin
                objectName: "assetBinChoice"
                Layout.fillWidth: true
                model: ["未归档"].concat(Array.from(studio.bins))
            }
            BodyText { text: "关键词" }
            Entry {
                id: keywords
                objectName: "assetKeywords"
                placeholderText: "用逗号分隔，如 海边，日落，远景"
                maximumLength: 1200
                onAccepted: notesDialog.apply()
            }
            CheckBox { id: favorite; objectName: "assetFavorite"; text: "加入收藏" }
            BodyText { id: notesError; visible: !!text; color: "#ffa89d" }
            ConfirmButtons {
                acceptText: "保存"
                ready: !studio.busy
                onAccepted: notesDialog.apply()
                onCanceled: notesDialog.close()
            }
        }
    }

    NativeDialogs.FolderDialog {
        id: cachePicker
        objectName: "cachePicker"
        title: "选择缓存位置"
        onAccepted: studio.setCacheRoot(selectedFolder)
    }
    NativeDialogs.FolderDialog {
        id: projectLocation
        title: "选择项目保存位置"
        onAccepted: {
            ui.window.parentDirectory = selectedFolder
            projectName.text = ui.window.nameMode === "copy" ? studio.projectName + " 副本"
                              : ui.window.nameMode === "freshSample" ? "沿海公路 原始示例" : ""
            nameDialog.open()
        }
    }
    NativeDialogs.FolderDialog {
        id: libraryDialog
        title: "打开 .dramalib 素材库文件夹"
        onAccepted: if (studio.openLibrary(selectedFolder)) ui.window.chooseProject()
    }
    NativeDialogs.FileDialog {
        id: filesDialog
        title: "导入素材"
        fileMode: NativeDialogs.FileDialog.OpenFiles
        nameFilters: studio.mediaFilters
        onAccepted: studio.importFiles(selectedFiles, ui.window.mediaGroup, ui.window.mediaBin)
    }
    NativeDialogs.FolderDialog {
        id: folderDialog
        title: ui.window.mediaGroup === "cloud" ? "选择本机云盘同步文件夹" : "批量导入所选文件夹内的素材"
        onAccepted: studio.importFolder(selectedFolder, ui.window.mediaGroup, ui.window.mediaBin)
    }
    NativeDialogs.FileDialog {
        id: replacementDialog
        property string assetId
        fileMode: NativeDialogs.FileDialog.OpenFile
        nameFilters: filesDialog.nameFilters
        onAccepted: studio.relinkAsset(assetId, selectedFile)
    }
    NativeDialogs.FileDialog {
        id: screenshotDialog
        title: "保存当前帧"
        fileMode: NativeDialogs.FileDialog.SaveFile
        nameFilters: ["PNG 图片 (*.png)"]
        defaultSuffix: "png"
        onAccepted: studio.snapshot(selectedFile)
    }
    NativeDialogs.FileDialog {
        id: importSrt
        title: "导入到" + studio.trackLabel(studio.activeTrack) + " · 按 SRT 原时间码排列"
        fileMode: NativeDialogs.FileDialog.OpenFile
        nameFilters: ["UTF-8 字幕 (*.srt)"]
        onAccepted: studio.importSubtitles(selectedFile)
    }
    NativeDialogs.FileDialog {
        id: subtitlesDialog
        title: "导出 UTF-8 字幕"
        fileMode: NativeDialogs.FileDialog.SaveFile
        nameFilters: ["SubRip 字幕 (*.srt)"]
        defaultSuffix: "srt"
        onAccepted: studio.exportSubtitles(selectedFile, exportDialog.visible && exportDialog.markedOnly)
    }
    NativeDialogs.FileDialog {
        id: movieDialog
        title: "导出 MP4 到新文件"
        fileMode: NativeDialogs.FileDialog.SaveFile
        nameFilters: ["MP4 视频 (*.mp4)"]
        defaultSuffix: "mp4"
        onAccepted: {
            if (studio.exportMp4(selectedFile, [0, 540, 720, 1080, 2160][resolution.selected],
                                 [27, 21, 17][quality.selected], exportDialog.markedOnly))
                exportDialog.close()
        }
    }
    NativeDialogs.FileDialog {
        id: toolPicker
        title: "选择 " + ui.window.toolName + ".exe"
        nameFilters: ["应用程序 (*.exe)"]
        onAccepted: studio.configureTool(ui.window.toolName, selectedFile)
    }

    Sheet {
        id: nameDialog
        title: ui.window.nameMode === "rename" ? "重命名项目" : ui.window.nameMode === "copy" ? "另存为新项目"
               : ui.window.nameMode === "freshSample" ? "从原始示例新建" : "新建项目"
        function submit() {
            if (studio.busy || !projectName.text.trim()) return
            const ok = ui.window.nameMode === "rename" ? studio.renameProject(projectName.text)
                     : ui.window.nameMode === "copy" ? studio.saveCopy(ui.window.parentDirectory, projectName.text)
                     : studio.newProject(ui.window.parentDirectory, projectName.text, ui.window.nameMode === "freshSample")
            if (ok) close()
            else nameError.text = studio.status
        }
        onOpened: {
            nameError.text = ""
            projectName.forceActiveFocus()
            projectName.selectAll()
        }
        contentItem: ColumnLayout {
            spacing: 12
            BodyText { text: "项目名称" }
            Entry {
                id: projectName
                objectName: "projectNameField"
                placeholderText: "输入项目名称"
                maximumLength: 80
                onAccepted: nameDialog.submit()
            }
            BodyText {
                visible: ui.window.nameMode !== "rename"
                text: ui.window.parentDirectory.toString().replace(/^file:\/\/\//, "")
                font.pixelSize: 12
                color: "#a1a6af"
                maximumLineCount: 2
                elide: Text.ElideMiddle
            }
            BodyText { id: nameError; visible: text.length > 0; color: "#ffac89" }
            ConfirmButtons {
                acceptText: ["new", "freshSample"].includes(ui.window.nameMode) ? "创建项目" : "保存"
                ready: projectName.text.trim().length > 0
                onAccepted: nameDialog.submit()
                onCanceled: nameDialog.close()
            }
        }
    }

    Sheet {
        id: projectDialog
        title: "选择项目"
        contentItem: ListView {
            implicitHeight: Math.min(340, contentHeight)
            clip: true
            spacing: 4
            model: studio.projects
            delegate: StudioButton {
                required property var modelData
                width: ListView.view.width
                text: modelData.name
                leading: true
                soft: true
                onClicked: if (studio.openProject(modelData.id)) projectDialog.close()
            }
        }
    }

    Sheet {
        id: captionDialog
        title: "添加字幕"
        onOpened: captionField.forceActiveFocus()
        function submit() {
            if (!captionField.text.trim()) return
            studio.addCaption(captionField.text.trim())
            close()
        }
        contentItem: ColumnLayout {
            spacing: 12
            BodyText { text: "插入位置  " + studio.timecode(studio.frame) }
            Entry {
                id: captionField
                objectName: "captionField"
                maximumLength: 600
                placeholderText: "输入字幕内容"
                onAccepted: captionDialog.submit()
            }
            ConfirmButtons {
                acceptText: "添加到" + studio.trackLabel(studio.activeTrack)
                ready: captionField.text.trim().length > 0
                onAccepted: captionDialog.submit()
                onCanceled: captionDialog.close()
            }
        }
    }

    Connections {
        target: studio
        function onConfirmTrackRemoval(track, count) {
            trackRemoval.track = track
            trackRemoval.count = count
            trackRemoval.open()
        }
        function onConfirmTrim(id, left, right, bypassSnap) {
            reanchorDialog.bypassSnap = bypassSnap
            reanchorDialog.clipId = id
            reanchorDialog.leftFrames = left
            reanchorDialog.rightFrames = right
            reanchorDialog.open()
        }
    }
    Sheet {
        id: trackRemoval
        objectName: "confirmTrackRemoval"
        property string track
        property int count
        title: "删除" + studio.trackLabel(track) + "？"
        contentItem: ColumnLayout {
            spacing: 14
            BodyText { text: "这条轨道上的 " + trackRemoval.count + " 个片段也会从时间线移除。素材库和原文件会保留，可按 Ctrl+Z 撤销。" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                StudioButton { text: "取消"; soft: true; onClicked: trackRemoval.close() }
                StudioButton {
                    text: "删除轨道及片段"
                    objectName: "deleteTrackConfirmed"
                    primary: true
                    onClicked: {
                        trackRemoval.close()
                        studio.removeTrack(trackRemoval.track, true)
                    }
                }
            }
        }
    }

    Sheet {
        id: reanchorDialog
        property bool bypassSnap
        property string clipId
        property int leftFrames
        property int rightFrames
        title: "保留连接片段？"
        contentItem: ColumnLayout {
            spacing: 14
            BodyText { text: "修剪会裁掉画中画或音频的连接点。继续后，这些片段将连接到保留部分最近的一端，起始时间可能改变。" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                StudioButton { text: "取消"; soft: true; onClicked: reanchorDialog.close() }
                StudioButton {
                    text: "调整连接点并修剪"
                    primary: true
                    onClicked: {
                        reanchorDialog.close()
                        studio.trimClip(reanchorDialog.clipId, reanchorDialog.leftFrames, reanchorDialog.rightFrames,
                                        true, reanchorDialog.bypassSnap)
                    }
                }
            }
        }
    }

    Sheet {
        id: deleteDialog
        property int affected: 0
        title: "处理连接片段"
        contentItem: ColumnLayout {
            spacing: 14
            BodyText { text: "所选主线片段连接了 " + deleteDialog.affected + " 个片段。保留间隙可使它们停留在原位置。" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                StudioButton { text: "取消"; soft: true; onClicked: deleteDialog.close() }
                StudioButton { text: "一并删除"; soft: true; onClicked: { deleteDialog.close(); studio.removeConfirmed(false) } }
                StudioButton { text: "保留间隙"; primary: true; onClicked: { deleteDialog.close(); studio.removeConfirmed(true) } }
            }
        }
    }

    Sheet {
        id: cropDialog
        title: "画面适配"
        onOpened: cropChoice.selected = (studio.selection.settings?.cover ?? studio.sample) ? 1 : 0
        contentItem: ColumnLayout {
            spacing: 14
            ChoiceStrip { id: cropChoice; options: ["完整显示", "裁剪并填满画布"] }
            BodyText { text: "裁剪后可在视频面板调整缩放、水平位置和垂直位置。" }
            ConfirmButtons {
                onAccepted: { studio.adjust("cover", cropChoice.selected === 1, true); cropDialog.close() }
                onCanceled: cropDialog.close()
            }
        }
    }

    Sheet {
        id: exportDialog
        objectName: "exportDialog"
        title: "导出视频"
        readonly property bool markedOnly: studio.hasTimelineRange && exportScope.selected === 1
        onAboutToShow: { exportScope.selected = studio.hasTimelineRange ? 1 : 0; resolution.selected = 0 }
        contentItem: ColumnLayout {
            spacing: ui.height < 660 ? 8 : 14
            BodyText {
                text: studio.projectName
                font.bold: true
                font.pixelSize: 15
                maximumLineCount: 2
                elide: Text.ElideMiddle
            }
            BodyText {
                text: studio.ratio + "   ·   " + studio.fps.toFixed(2) + " 帧/秒   ·   " +
                      studio.timecode(exportDialog.markedOnly ? studio.timelineOut - studio.timelineIn : studio.frames)
                color: "#a1a6af"
            }
            ChoiceStrip {
                id: exportScope
                objectName: "exportScope"
                visible: studio.hasTimelineRange
                options: ["完整时间线", "仅导出选段"]
            }
            BodyText {
                visible: exportDialog.markedOnly
                text: studio.timecode(studio.timelineIn) + "  至  " +
                      studio.timecode(Math.max(0, studio.timelineOut - 1)) + "  ·  " +
                      (studio.timelineOut - studio.timelineIn) + " 帧"
                color: "#78e8d5"
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#383c43" }
            BodyText { text: "分辨率（短边）    项目尺寸 " + studio.projectSettings.width + " × " + studio.projectSettings.height }
            ChoiceStrip { id: resolution; options: ["原尺寸", "540p", "720p", "1080p", "2160p"]; selected: 0 }
            BodyText { text: "画质" }
            ChoiceStrip { id: quality; options: ["小文件", "标准", "高画质"]; selected: 1 }
            BodyText { text: "MP4   ·   H.264   ·   AAC 双声道   ·   " + (studio.projectSettings.audioRate / 1000) + " kHz"; color: "#a1a6af" }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 12
                StudioButton {
                    text: "单独导出字幕"
                    soft: true
                    enabled: studio.clips.some(item => item.kind === "text" &&
                        (!exportDialog.markedOnly || (item.start < studio.timelineOut &&
                                                     item.start + item.length > studio.timelineIn)))
                    onClicked: subtitlesDialog.open()
                }
                Item { Layout.fillWidth: true }
                StudioButton { text: "取消"; soft: true; onClicked: exportDialog.close() }
                StudioButton {
                    text: "选择位置并导出"
                    enabled: !studio.busy && studio.frames > 0
                    glyph: "export"
                    primary: true
                    onClicked: movieDialog.open()
                }
            }
        }
    }

    component ProjectChoice: ComboBox {
        id: choice
        Layout.fillWidth: true
        Layout.preferredHeight: 34
        font.pixelSize: 13
        hoverEnabled: true
        textRole: "label"
        valueRole: "value"
        palette.window: "#25292f"
        palette.button: "#2d3138"
        palette.buttonText: "#eff2f5"
        palette.text: "#eff2f5"
        palette.dark: "#b9c1cb"
        palette.mid: "#474d57"
        palette.highlight: "#20413e"
        palette.highlightedText: "#55ebd2"
        background: Rectangle {
            radius: 5
            color: choice.hovered ? "#30353c" : "#171a1f"
            border.color: choice.activeFocus || choice.down ? "#55ebd2" : "#3a4048"
        }
        delegate: ItemDelegate {
            id: option
            required property int index
            width: choice.width
            height: 33
            text: choice.textAt(index)
            font: choice.font
            highlighted: choice.highlightedIndex === index
            contentItem: Text {
                text: option.text
                font: choice.font
                color: option.highlighted || choice.currentIndex === option.index ? "#55ebd2" : "#e6eaef"
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            background: Rectangle { color: option.highlighted ? "#20413e" : "#25292f" }
        }
    }

    Sheet {
        id: settings
        objectName: "projectSettingsDialog"
        title: "项目设置"
        width: Math.min(536, ui.width - 40)
        readonly property bool editPage: sections.selected === 0
        readonly property bool mediaPage: sections.selected === 1
        readonly property bool performancePage: sections.selected === 2
        readonly property var perf: visible && performancePage ? studio.performance : ({})
        readonly property bool dropRate: timebase.currentValue === "30000/1001" || timebase.currentValue === "60000/1001"
        readonly property bool interlaceRate: ["25/1", "30/1", "30000/1001"].includes(timebase.currentValue)
        readonly property string issue: {
            if (Number(frameWidth.text) < 64 || Number(frameHeight.text) < 64 ||
                Number(frameWidth.text) > 4096 || Number(frameHeight.text) > 4096 ||
                Number(frameWidth.text) % 2 || Number(frameHeight.text) % 2)
                return "宽度和高度应为 64 至 4096 之间的偶数。"
            if (scan.currentIndex > 0 && !interlaceRate)
                return "隔行扫描支持 25、29.97 或 30 帧/秒。"
            if (scan.currentIndex > 0 && Number(frameHeight.text) % 4)
                return "隔行扫描要求高度是 4 的倍数。"
            if (displayFormat.currentValue === "drop" && !dropRate)
                return "丢帧时间码适用于 29.97 或 59.94 帧/秒。"
            return ""
        }
        property string errorMessage: ""
        function customize() {
            mode.currentIndex = 0
            errorMessage = ""
        }
        function load(p) {
            mode.currentIndex = Math.max(0, mode.indexOfValue(p.preset))
            frameWidth.text = String(p.width)
            frameHeight.text = String(p.height)
            timebase.currentIndex = timebase.indexOfValue(p.fps)
            pixels.currentIndex = pixels.indexOfValue(p.pixelAspect)
            scan.currentIndex = scan.indexOfValue(p.fieldOrder)
            displayFormat.currentIndex = displayFormat.indexOfValue(p.display)
            sampling.currentIndex = sampling.indexOfValue(p.audioRate)
            errorMessage = ""
        }
        function apply() {
            errorMessage = studio.applyProjectSettings({
                preset: mode.currentValue, width: Number(frameWidth.text), height: Number(frameHeight.text),
                fps: timebase.currentValue, pixelAspect: pixels.currentValue, fieldOrder: scan.currentValue,
                display: displayFormat.currentValue, audioRate: sampling.currentValue
            })
            if (!errorMessage) close()
        }
        onAboutToShow: {
            sections.selected = 0
            load(studio.projectSettings)
        }
        contentItem: ColumnLayout {
            spacing: 12
            ChoiceStrip {
                id: sections
                objectName: "projectSections"
                options: ["编辑参数", "媒体工具", "性能设置"]
                onChosen: (index) => { if (index === 2) studio.refreshPerformance() }
            }
            GridLayout {
                visible: settings.editPage
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 22
                rowSpacing: ui.height < 680 ? 7 : 11
                BodyText { text: "编辑模式"; Layout.fillWidth: false }
                ProjectChoice {
                    id: mode
                    objectName: "projectPreset"
                    Accessible.name: "编辑模式"
                    model: [
                        {value:"自定义", label:"自定义"},
                        {value:"高清横屏", label:"高清横屏   ·   1920 × 1080   30p", w:1920, h:1080, rate:"30/1"},
                        {value:"竖屏短剧", label:"竖屏短剧   ·   1080 × 1920   30p", w:1080, h:1920, rate:"30/1"},
                        {value:"超高清 4K", label:"超高清 4K   ·   3840 × 2160   30p", w:3840, h:2160, rate:"30/1"},
                        {value:"电影", label:"电影   ·   1920 × 1080   24p", w:1920, h:1080, rate:"24/1"},
                        {value:"高清电视", label:"高清电视   ·   1920 × 1080   25p", w:1920, h:1080, rate:"25/1"},
                        {value:"高帧率", label:"高帧率   ·   1920 × 1080   60p", w:1920, h:1080, rate:"60/1"},
                        {value:"方形", label:"方形   ·   1080 × 1080   30p", w:1080, h:1080, rate:"30/1"}
                    ]
                    onActivated: index => {
                        if (index === 0) { settings.customize(); return }
                        const p = model[index]
                        settings.load({preset:p.value, width:p.w, height:p.h, fps:p.rate,
                                       pixelAspect:"1/1", fieldOrder:"progressive", display:"timecode", audioRate:48000})
                    }
                }
                BodyText { text: "时间基准"; Layout.fillWidth: false }
                ProjectChoice {
                    id: timebase
                    objectName: "projectFps"
                    Accessible.name: "时间基准"
                    model: [
                        {value:"24000/1001", label:"23.976 帧/秒   ·   24000/1001"},
                        {value:"24/1", label:"24 帧/秒"}, {value:"25/1", label:"25 帧/秒"},
                        {value:"30000/1001", label:"29.97 帧/秒   ·   30000/1001"},
                        {value:"30/1", label:"30 帧/秒"}, {value:"50/1", label:"50 帧/秒"},
                        {value:"60000/1001", label:"59.94 帧/秒   ·   60000/1001"},
                        {value:"60/1", label:"60 帧/秒"}
                    ]
                    onActivated: settings.customize()
                }
                BodyText { text: "帧大小"; Layout.fillWidth: false }
                RowLayout {
                    spacing: 10
                    Entry {
                        id: frameWidth
                        objectName: "projectWidth"
                        Accessible.name: "帧宽度"
                        Layout.preferredWidth: 100
                        Layout.preferredHeight: 34
                        padding: 7
                        maximumLength: 4
                        validator: IntValidator { bottom: 0; top: 9999 }
                        onTextEdited: settings.customize()
                    }
                    BodyText { text: "×"; Layout.fillWidth: false }
                    Entry {
                        id: frameHeight
                        objectName: "projectHeight"
                        Accessible.name: "帧高度"
                        Layout.preferredWidth: 100
                        Layout.preferredHeight: 34
                        padding: 7
                        maximumLength: 4
                        validator: IntValidator { bottom: 0; top: 9999 }
                        onTextEdited: settings.customize()
                    }
                    BodyText { text: "像素"; Layout.fillWidth: false; color: "#a1a6af" }
                }
                BodyText { text: "像素长宽比"; Layout.fillWidth: false }
                ProjectChoice {
                    id: pixels
                    objectName: "projectPixelAspect"
                    Accessible.name: "像素长宽比"
                    model: [
                        {value:"1/1", label:"1:1   ·   方形像素"}, {value:"4/3", label:"4:3"},
                        {value:"3/2", label:"3:2"}, {value:"2/1", label:"2:1"},
                        {value:"8/9", label:"8:9"}, {value:"32/27", label:"32:27"},
                        {value:"16/15", label:"16:15"}, {value:"64/45", label:"64:45"}
                    ]
                    onActivated: settings.customize()
                }
                BodyText { text: "场序"; Layout.fillWidth: false }
                ProjectChoice {
                    id: scan
                    objectName: "projectFieldOrder"
                    Accessible.name: "场序"
                    model: [{value:"progressive", label:"逐行扫描"}, {value:"tff", label:"隔行扫描   ·   上场优先"},
                            {value:"bff", label:"隔行扫描   ·   下场优先"}]
                    onActivated: settings.customize()
                }
                BodyText { text: "显示格式"; Layout.fillWidth: false }
                ProjectChoice {
                    id: displayFormat
                    objectName: "projectDisplay"
                    Accessible.name: "显示格式"
                    model: [{value:"timecode", label:"时间码   ·   时:分:秒:帧"}, {value:"frames", label:"帧数"},
                            {value:"milliseconds", label:"时:分:秒.毫秒"}, {value:"drop", label:"丢帧时间码   ·   DF"}]
                    onActivated: settings.customize()
                }
                BodyText { text: "音频采样率"; Layout.fillWidth: false }
                ProjectChoice {
                    id: sampling
                    objectName: "projectAudioRate"
                    Accessible.name: "音频采样率"
                    model: [{value:44100, label:"44100 Hz"}, {value:48000, label:"48000 Hz"}]
                    onActivated: settings.customize()
                }
            }
            BodyText {
                visible: settings.editPage
                text: settings.issue || settings.errorMessage ||
                      (timebase.currentValue !== studio.projectSettings.fps && studio.frames > 0
                       ? "换帧率会将所有轨道（含锁定轨道）的剪辑点、字幕和标记对齐到最近一帧。可撤销。"
                       : "当前项目   ·   " + studio.projectName)
                color: settings.issue || settings.errorMessage ? "#ffa89d" : "#a1a6af"
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            ColumnLayout {
                visible: settings.mediaPage
                Layout.fillWidth: true
                spacing: 14
                BodyText { text: studio.projectName; font.bold: true; maximumLineCount: 1; elide: Text.ElideMiddle }
                RowLayout {
                    BodyText { text: studio.projectPath; color: "#a1a6af"; maximumLineCount: 2; elide: Text.ElideMiddle }
                    StudioButton { text: "打开目录"; soft: true; enabled: !!studio.projectPath; onClicked: studio.revealProject() }
                }
                Repeater {
                    model: ["ffmpeg", "ffprobe"]
                    delegate: RowLayout {
                        id: toolRow
                        required property string modelData
                        Layout.fillWidth: true
                        BodyText {
                            text: (toolRow.modelData === "ffmpeg" ? studio.ffmpegPath : studio.ffprobePath) || "尚未配置"
                            maximumLineCount: 2
                            elide: Text.ElideMiddle
                            color: "#b9bec6"
                        }
                        StudioButton {
                            text: "选择 " + toolRow.modelData
                            soft: true
                            enabled: !studio.busy
                            onClicked: { ui.window.toolName = toolRow.modelData; toolPicker.open() }
                        }
                    }
                }
                BodyText {
                    text: studio.status || "媒体工具路径为本机设置，选择后立即生效。"
                    color: "#a2d8cf"
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
            ColumnLayout {
                visible: settings.performancePage
                Layout.fillWidth: true
                spacing: 12
                RowLayout {
                    BodyText { text: "预览与播放"; font.bold: true }
                    StudioButton {
                        objectName: "refreshPerformance"
                        text: "刷新设备和缓存"
                        soft: true
                        onClicked: studio.refreshPerformance()
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 22
                    rowSpacing: 12
                    BodyText { text: "预览清晰度"; Layout.fillWidth: false }
                    ChoiceStrip {
                        objectName: "performancePreview"
                        readonly property var widths: [640, 1100, 1920]
                        options: ["流畅", "均衡", "高清"]
                        controlled: true
                        selected: widths.indexOf(settings.perf.previewWidth)
                        onChosen: (index) => studio.setPreviewWidth(widths[index])
                    }
                    BodyText { text: "音频输出设备"; Layout.fillWidth: false }
                    ProjectChoice {
                        objectName: "performanceOutputDevice"
                        Accessible.name: "音频输出设备"
                        Layout.preferredWidth: 300
                        textRole: "name"
                        valueRole: "id"
                        model: settings.perf.devices || []
                        currentIndex: {
                            const devices = settings.perf.devices || []
                            for (let i = 0; i < devices.length; ++i)
                                if (devices[i].id === settings.perf.deviceId) return i
                            return devices.length ? 0 : -1
                        }
                        onActivated: studio.setOutputDevice(currentValue)
                    }
                }
                BodyText {
                    text: "更改立即生效。预览清晰度不影响导出画质。"
                    color: "#a1a6af"
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#383c43" }
                RowLayout {
                    BodyText { text: "当前项目缓存"; font.bold: true; Layout.fillWidth: false }
                    BodyText {
                        objectName: "cacheSize"
                        text: "已用 " + (settings.perf.cacheSize || "—") + "  ·  " + (settings.perf.cacheCount || 0) + " 个文件"
                        color: "#a2d8cf"
                        horizontalAlignment: Text.AlignRight
                    }
                    StudioButton {
                        objectName: "clearCache"
                        text: "清理缓存"
                        soft: true
                        enabled: !studio.busy && !!studio.projectPath && settings.perf.cacheCount > 0
                        onClicked: clearCacheDialog.open()
                    }
                }
                BodyText {
                    objectName: "cachePath"
                    text: "缓存位置    " + (settings.perf.cachePath || "暂无")
                    maximumLineCount: 2
                    elide: Text.ElideMiddle
                }
                RowLayout {
                    StudioButton {
                        objectName: "chooseCache"
                        text: "选择目录"
                        soft: true
                        enabled: !studio.busy
                        onClicked: cachePicker.open()
                    }
                    StudioButton {
                        objectName: "resetCache"
                        text: "恢复默认"
                        soft: true
                        enabled: !studio.busy && !!settings.perf.customCache
                        onClicked: studio.setCacheRoot("")
                    }
                    Item { Layout.fillWidth: true }
                    StudioButton {
                        objectName: "revealCache"
                        text: "打开缓存目录"
                        soft: true
                        enabled: !!settings.perf.cachePath
                        onClicked: studio.revealCache()
                    }
                }
                BodyText {
                    objectName: "performanceStatus"
                    text: studio.status || "清理仅影响本软件为当前项目生成的缓存。"
                    color: "#a2d8cf"
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#383c43" }
            RowLayout {
                Layout.fillWidth: true
                StudioButton { text: "打开输出目录"; visible: settings.mediaPage && !!studio.lastOutput; soft: true; onClicked: studio.revealOutput() }
                Item { Layout.fillWidth: true }
                StudioButton { text: settings.editPage ? "取消" : "关闭"; soft: true; onClicked: settings.close() }
                StudioButton {
                    objectName: "applyProjectSettings"
                    visible: settings.editPage
                    text: "应用设置"
                    primary: true
                    enabled: !studio.busy && !!studio.projectPath && !settings.issue
                    onClicked: settings.apply()
                }
            }
        }
    }

    Sheet {
        id: clearCacheDialog
        objectName: "clearCacheDialog"
        title: "清理当前项目缓存？"
        contentItem: ColumnLayout {
            spacing: 14
            BodyText {
                text: "将清理本软件为“" + studio.projectName + "”生成的缓存（"
                      + (settings.perf.cacheSize || "—") + "）。原素材和项目文件会保留。"
            }
            BodyText {
                text: settings.perf.cachePath || ""
                color: "#a1a6af"
                maximumLineCount: 2
                elide: Text.ElideMiddle
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                StudioButton { text: "取消"; soft: true; onClicked: clearCacheDialog.close() }
                StudioButton {
                    objectName: "confirmClearCache"
                    text: "确认清理"
                    primary: true
                    enabled: !studio.busy && !!studio.projectPath && settings.perf.cacheCount > 0
                    onClicked: {
                        clearCacheDialog.close()
                        studio.clearCache()
                    }
                }
            }
        }
    }

    Sheet {
        id: help
        title: "DramaEditor  ·  操作指南"
        width: Math.min(500, ui.width - 50)
        contentItem: ColumnLayout {
            spacing: ui.height < 730 ? 4 : 9
            BodyText { text: "视频、图片、音频和 UTF-8 SRT 字幕都可以拖到任意轨道。单击轨道选择插入位置。拖动片段中部可以换轨，拖动边缘可修剪。点 + 轨道添加，右键轨道名称可删除。上方视频覆盖下方视频。" }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#383c43" }
            Repeater {
                model: [["新建 / 打开 / 保存", "Ctrl+N / O / S"], ["导入素材 / 导出视频", "Ctrl+I / E"],
                        ["入点 / 出点 / 追加素材选段", "I / O / E"],
                        ["播放选段 / 清除选段", "Shift+空格 / Alt+X"],
                        ["播放暂停 / 逐帧", "空格 / ← →"], ["选择 / 切割工具", "V / B 或 C"],
                        ["剪掉左侧 / 剪掉右侧", "Q / W"], ["标记 / 吸附 / 监听静音","M / S / Shift+M"],
                        ["定格 / 变速 / 镜像 / 倒放","Alt+F / Ctrl+R / Alt+H / Alt+R"],
                        ["界面缩放 / 重置","Ctrl+= 或 Ctrl+− / Ctrl+0"],
                        ["分割 / 复制 / 删除", "Ctrl+B / Ctrl+D / Delete"], ["撤销 / 重做", "Ctrl+Z / Ctrl+Shift+Z"],
                        ["字幕 / 保存当前帧", "Ctrl+T / Ctrl+Shift+E"], ["全屏 / 退出", "F / Esc"],
                        ["放大 / 缩小 / 适配", "+ / − / Shift+Z"]]
                delegate: RowLayout {
                    id: helpRow
                    required property var modelData
                    Layout.fillWidth: true
                    BodyText { text: helpRow.modelData[0] }
                    Text { text: helpRow.modelData[1]; color: "#70e6cf"; font.pixelSize: 13 }
                }
            }
            BodyText {
                visible: studio.sample
                color: "#a1a6af"
                text: "沿海公路示例使用参考稿内的静态图片和本地合成配乐。可另存副本，或新建项目导入自己的原片。"
            }
        }
    }

    Sheet {
        id: closeDialog
        title: "任务仍在进行"
        contentItem: ColumnLayout {
            spacing: 16
            BodyText { text: "关闭编辑器将取消当前任务。已保存的剪辑可以重新打开。" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                StudioButton { text: "继续任务"; primary: true; onClicked: closeDialog.close() }
                StudioButton {
                    text: "取消任务并退出"
                    soft: true
                    onClicked: {
                        closeDialog.close()
                        ui.window.closeAfterJob = true
                        if (studio.busy) studio.cancelJob()
                        else ui.window.close()
                    }
                }
            }
        }
    }
}
