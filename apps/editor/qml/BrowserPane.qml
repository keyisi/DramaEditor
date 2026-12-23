pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

Item {
    id: pane

    signal importRequested(string group)
    signal folderRequested(string group)
    signal binRequested(string name, bool remove)
    signal organizeRequested(var asset)
    signal captionRequested()
    signal importSubtitlesRequested()
    signal relinkRequested(string assetId, string assetName)
    signal sampleRequested()

    property int category: 0
    property int libraryTab: 0
    property string selectedBin: ""
    property bool searching: false
    readonly property bool showBins: category === 0 && libraryTab < 3
    readonly property string activeBin: showBins && studio.bins.indexOf(selectedBin) >= 0 ? selectedBin : ""
    readonly property string query: searching ? searchBox.text.trim().toLowerCase() : ""
    property bool listMode: false
    property real uiScale: 1
    readonly property real em: Math.max(12, Math.min(16, width / 24, width * uiScale * 0.0091 / 0.30))
    readonly property int fontSize: Math.round(em)
    readonly property int padding: Math.round(em * (width <= 360 ? 0.65 : 0.9))
    readonly property int gap: Math.round(em * 0.7)
    readonly property int buttonHeight: Math.round(em * 2.28)
    readonly property color accent: "#55ebd2"
    readonly property color panel: "#1a1c20"
    readonly property color subdued: "#a1a6af"
    // Keep category IDs stable for the remaining tools. The library owns all project media.
    readonly property var navigationIds: [0, 2, 3, 4, 5, 6, 7, 8, 9]
    readonly property var labels: ["素材库", "", "音乐", "音效", "文字",
                                   "转场", "特效", "滤镜", "贴纸", "模板"]
    readonly property var icons: ["film", "folder", "music", "audio", "text",
                                  "transition", "star", "filter", "sticker", "grid"]
    readonly property bool market: category === 0 && libraryTab === 4
    readonly property string group: category === 2 ? "music" : category === 3 ? "sound"
                                    : category === 0 && libraryTab === 3 ? "cloud" : "local"
    readonly property bool audioOnly: category === 2 || category === 3
    readonly property var selectedClip: studio.selection || ({})
    readonly property bool canApply: !studio.busy && !studio.tracks[selectedClip.track]?.locked
                                     && (selectedClip.kind === "video" || selectedClip.kind === "image")
    readonly property var assets: {
        const all = studio.assets
        const result = []
        const terms = query ? query.split(/\s+/) : []
        for (let i = 0; i < all.length; ++i) {
            const asset = all[i]
            if (activeBin && asset.bin !== activeBin) continue
            if (query) {
                const haystack = [asset.name, asset.bin, asset.keywords.join(" ")].join(" ").toLowerCase()
                if (terms.some(word => !haystack.includes(word))) continue
            }
            if (category === 0) {
                if (libraryTab === 1 && !asset.used) continue
                if (libraryTab === 2 && !asset.favorite) continue
                if (libraryTab === 3 && asset.group !== "cloud") continue
                if (market && !(asset.sample || asset.group === "sample")) continue
                result.push(asset)
            } else if (category === 2) {
                if (asset.group === "music" || (asset.kind === "audio" && asset.group !== "sound"))
                    result.push(asset)
            } else if (category === 3) {
                if (asset.group === "sound")
                    result.push(asset)
            }
        }
        return result
    }

    Connections {
        target: studio
        function onAssetsImported(group, firstId) {
            pane.stopSearch()
            const first = studio.assets.find(asset => asset.id === firstId)
            pane.showCategory(group === "music" ? 2 : group === "sound" ? 3 : 0)
            pane.libraryTab = group === "cloud" ? 3 : 0
            shelf.clearSelection()
            pane.selectedBin = first?.bin || ""
            Qt.callLater(function() {
                const index = pane.assets.findIndex(asset => asset.id === firstId)
                if (index < 0) return
                shelf.currentIndex = index
                shelf.positionViewAtIndex(index, GridView.Contain)
            })
        }
    }

    function resetFilters() {
        stopSearch()
        selectedBin = ""
        libraryTab = 0
        shelf.clearSelection()
    }

    function openBin(name) {
        showCategory(0)
        selectedBin = name
    }

    function findMedia() {
        if (category >= 4 || market) openBin("")
        searching = true
        searchBox.forceActiveFocus()
        searchBox.selectAll()
    }

    function stopSearch() {
        if (searchBox.activeFocus) shelf.forceActiveFocus()
        searchBox.clear()
        searching = false
    }

    function showCategory(index) {
        const row = navigationIds.indexOf(index)
        if (row < 0)
            return
        if (index !== category || index === 0)
            resetFilters()
        category = index
        const y = navList.y + row * (navList.spacing + navList.rowHeight)
        if (y < navScroll.contentY)
            navScroll.contentY = Math.max(0, y - navList.y)
        else if (y + navList.rowHeight > navScroll.contentY + navScroll.height)
            navScroll.contentY = Math.min(navScroll.contentHeight - navScroll.height,
                                          y + navList.rowHeight + navList.y - navScroll.height)
    }

    function durationText(asset) {
        const seconds = Math.max(0, Math.round(asset.frames / Math.max(1, studio.fps)))
        function pad(n) { return (n < 10 ? "0" : "") + n }
        if (asset.offline)
            return "离线"
        if (!seconds && asset.kind === "image")
            return "图片"
        return (seconds >= 3600 ? pad(Math.floor(seconds / 3600)) + ":" : "")
                + pad(Math.floor(seconds / 60) % 60) + ":" + pad(seconds % 60)
    }

    function preview(asset) {
        if (asset && !asset.offline && !studio.busy)
            studio.previewAsset(asset.id)
    }

    function append(asset) {
        if (!asset || asset.offline || studio.busy)
            return
        const track = studio.activeTrack
        if (!studio.tracks[track]?.locked)
            studio.addAsset(asset.id, track, -1, audioOnly)
    }

    component ThinBar: ScrollBar {
        id: scrollIndicator
        width: 5
        padding: 0
        policy: ScrollBar.AsNeeded
        background: null
        contentItem: Rectangle {
            implicitWidth: 5
            implicitHeight: 24
            radius: 3
            visible: scrollIndicator.size < 1
            color: scrollIndicator.pressed ? "#70747d" : "#42454a"
        }
    }

    component Action: StudioButton {
        height: pane.buttonHeight
        iconSize: Math.round(pane.em * 1.35)
        font.pixelSize: pane.fontSize
        spacing: Math.round(pane.em * (pane.width < 370 ? 0.36 : 0.65))
        leftPadding: Math.round(pane.em * (pane.width < 370 ? 0.45 : 0.65))
        rightPadding: leftPadding
        soft: true
    }

    Rectangle {
        id: navigation
        width: Math.round((pane.width - 2) * 0.25)
        height: parent.height
        radius: 5
        color: pane.panel
        clip: true

        Flickable {
            id: navScroll
            anchors.fill: parent
            contentWidth: width
            contentHeight: navList.height + 2 * navList.y
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ThinBar {}

            Column {
                id: navList
                readonly property int rowHeight: Math.max(30, Math.min(Math.round(2.71 * pane.em),
                    Math.floor((navScroll.height - 2 * y - spacing * (pane.navigationIds.length - 1)) / pane.navigationIds.length)))
                x: Math.round(pane.em * (pane.width < 370 ? 0.3 : 0.55))
                y: Math.round(pane.em * 0.85)
                width: navigation.width - x * 2
                spacing: Math.round(0.24 * pane.em)
                Repeater {
                    model: pane.navigationIds
                    delegate: StudioButton {
                        required property int modelData
                        objectName: "browserCategory_" + modelData
                        width: navList.width
                        height: navList.rowHeight
                        active: modelData === pane.category
                        glyph: pane.icons[modelData]
                        iconSize: Math.round(1.35 * pane.em)
                        text: width >= 61 ? pane.labels[modelData] : ""
                        hint: text ? "" : pane.labels[modelData]
                        leading: !!text
                        spacing: width < 79 ? 3 : Math.round(pane.em * 0.65)
                        leftPadding: width < 79 ? 2 : Math.round(pane.em * 0.53)
                        rightPadding: 0
                        font.pixelSize: Math.max(10, Math.min(pane.fontSize,
                                           Math.floor((width - leftPadding - spacing - iconSize) / 4)))
                        onClicked: pane.showCategory(modelData)
                        onVisualFocusChanged: {
                            if (visualFocus)
                                navScroll.contentY = Math.max(0, Math.min(navScroll.contentHeight
                                                       - navScroll.height, y + navList.y - navScroll.height / 2))
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: section
        x: navigation.width + 2
        width: Math.max(0, pane.width - x)
        height: parent.height
        radius: 5
        color: pane.panel
        clip: true

        Item {
            id: heading
            width: parent.width
            height: Math.round(3.1 * pane.em)

            Row {
                anchors.fill: parent
                visible: pane.category === 0
                Repeater {
                    id: libraryTabs
                    model: ["全部", "在用", "收藏", "云素材", "示例"]
                    delegate: Button {
                        id: tab
                        required property string modelData
                        required property int index
                        readonly property bool selected: pane.libraryTab === index
                        objectName: "binTab_" + index
                        width: heading.width / libraryTabs.count
                        height: heading.height
                        hoverEnabled: true
                        text: modelData
                        font.pixelSize: Math.max(10, Math.min(pane.fontSize, Math.floor((width - 4) / 3)))
                        padding: 0
                        background: Rectangle {
                            color: "transparent"
                            border.color: tab.visualFocus ? pane.accent : "transparent"
                            Rectangle {
                                visible: tab.selected
                                width: tabLabel.implicitWidth + Math.round(pane.em * 0.5)
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                height: 2
                                color: pane.accent
                            }
                        }
                        contentItem: Text {
                            id: tabLabel
                            text: tab.text
                            font: tab.font
                            color: tab.selected || tab.hovered ? pane.accent : "#c6cad1"
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignHCenter
                        }
                        onClicked: {
                            if (pane.showBins !== (index < 3) || index === 4) {
                                pane.stopSearch()
                                pane.selectedBin = ""
                            }
                            pane.libraryTab = index
                        }
                    }
                }
            }
            Text {
                id: title
                visible: pane.category >= 2
                anchors.left: parent.left
                anchors.leftMargin: pane.padding
                anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: pane.fontSize
                color: "#e8e9eb"
                text: pane.labels[pane.category]
            }
            Text {
                visible: pane.category >= 5 && pane.category !== 8
                anchors.left: title.right
                anchors.right: parent.right
                anchors.margins: pane.padding
                anchors.verticalCenter: parent.verticalCenter
                text: pane.selectedClip.name || "未选择片段"
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
                color: pane.subdued
                font.pixelSize: Math.round(pane.em * 0.91)
            }
            Rectangle {
                z: -1
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: "#101115"
            }
        }

        Item {
            id: controls
            x: pane.padding
            y: heading.height + pane.padding
            width: section.width - 2 * x
            height: pane.buttonHeight
            visible: pane.category < 4

            Row {
                id: importActions
                visible: !pane.market && !selectionActions.visible
                spacing: pane.gap
                Action {
                    glyph: "importMedia"
                    text: pane.category === 2 ? "导入音乐" : pane.category === 3 ? "导入音效" : "导入素材"
                    enabled: !studio.busy
                    onClicked: pane.importRequested(pane.group)
                }
                Action {
                    objectName: "newMediaFolder"
                    glyph: "folder"
                    text: controls.width < 199 ? ""
                          : pane.showBins ? (controls.width > 265 ? "新建文件夹" : "新建")
                          : pane.group === "cloud" && controls.width > 240 ? "云盘目录" : "文件夹"
                    hint: pane.showBins ? "新建项目内文件夹  Ctrl+Shift+N"
                          : pane.group === "cloud" ? "选择本机云盘同步文件夹" : "导入磁盘文件夹"
                    enabled: !studio.busy
                    onClicked: pane.showBins ? pane.binRequested("", false) : pane.folderRequested(pane.group)
                }
            }
            Action {
                visible: pane.market && !pane.assets.length
                glyph: "plus"
                text: "添加沿海公路示例"
                enabled: !studio.busy
                onClicked: pane.sampleRequested()
            }
            Text {
                visible: pane.market && pane.assets.length > 0 && !selectionActions.visible
                anchors.verticalCenter: parent.verticalCenter
                text: "免费示例素材"
                color: pane.subdued
                font.pixelSize: pane.fontSize
            }
            Row {
                id: selectionActions
                visible: shelf.selectedCount > 1
                spacing: pane.gap
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "已选 " + shelf.selectedCount
                    color: pane.accent
                    font.pixelSize: pane.fontSize
                }
                Action {
                    objectName: "appendSelectedAssets"
                    glyph: "plus"
                    text: controls.width > 218 ? "添加到时间线" : "添加"
                    primary: true
                    enabled: shelf.canAppend
                    hint: shelf.hasOffline ? "有离线素材，请先重新链接"
                          : "按显示顺序追加到 " + studio.trackLabel(studio.activeTrack) + "  Ctrl+Enter"
                    onClicked: shelf.appendSelection()
                }
                StudioButton {
                    width: pane.buttonHeight
                    height: width
                    glyph: "close"
                    hint: "取消选择  Esc"
                    onClicked: shelf.clearSelection()
                }
            }
            Row {
                visible: !selectionActions.visible
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                readonly property int buttonSize: Math.round(pane.buttonHeight * 0.85)
                readonly property bool both: !pane.market && controls.width > importActions.width + 3 * buttonSize + 3
                id: views
                StudioButton {
                    objectName: "searchMedia"
                    visible: !pane.market && controls.width > importActions.width + 2 * views.buttonSize + 3
                    width: views.buttonSize
                    height: pane.buttonHeight
                    glyph: "search"
                    hint: "搜索名称、关键词或文件夹  Ctrl+F"
                    active: pane.searching
                    onClicked: pane.searching ? pane.stopSearch() : pane.findMedia()
                }
                Repeater {
                    model: ["grid", "list"]
                    delegate: StudioButton {
                        required property int index
                        required property string modelData
                        readonly property bool chosen: pane.listMode === (index === 1)
                        visible: views.both || !chosen
                        width: views.buttonSize
                        height: pane.buttonHeight
                        iconSize: Math.round(1.3 * pane.em)
                        glyph: modelData
                        active: views.both && chosen
                        hint: index === 0 ? "切换到网格" : "切换到列表"
                        onClicked: pane.listMode = index === 1
                    }
                }
            }
        }

        Column {
            id: filters
            x: pane.padding
            width: controls.width
            y: controls.y + controls.height
            topPadding: visible ? Math.round(pane.gap * 0.75) : 0
            spacing: Math.round(pane.gap * 0.65)
            visible: pane.category < 4 && ((pane.showBins && studio.bins.length > 0) || pane.searching)
            Row {
                id: binBar
                visible: pane.showBins && studio.bins.length > 0
                height: pane.buttonHeight
                spacing: 3
                ComboBox {
                    id: binSelector
                    objectName: "binSelector"
                    height: parent.height
                    width: filters.width - (pane.activeBin ? (height + parent.spacing) * 2 : 0)
                    model: ["所有文件夹"].concat(Array.from(studio.bins))
                    currentIndex: studio.bins.indexOf(pane.activeBin) + 1
                    onActivated: index => pane.selectedBin = index ? studio.bins[index - 1] : ""
                    font.pixelSize: pane.fontSize
                    contentItem: Text {
                        text: binSelector.displayText
                        textFormat: Text.PlainText
                        font: binSelector.font
                        color: pane.activeBin ? pane.accent : "#ccd0d6"
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 6
                    }
                    background: Rectangle { color: "#24272b"; radius: 4; border.color: "#363a40" }
                }
                StudioButton {
                    visible: !!pane.activeBin
                    enabled: !studio.busy
                    width: parent.height
                    height: width
                    glyph: "text"
                    hint: "重命名文件夹"
                    onClicked: pane.binRequested(pane.activeBin, false)
                }
                StudioButton {
                    visible: !!pane.activeBin
                    enabled: !studio.busy
                    width: parent.height
                    height: width
                    glyph: "delete"
                    hint: "移除文件夹，保留素材"
                    onClicked: pane.binRequested(pane.activeBin, true)
                }
            }
            Item {
                id: searchBar
                visible: pane.searching
                width: parent.width
                height: pane.buttonHeight
                TextField {
                    id: searchBox
                    objectName: "mediaSearchField"
                    anchors.fill: parent
                    rightPadding: closeSearch.width + 2
                    leftPadding: 9
                    placeholderText: "名称、关键词或文件夹"
                    font.pixelSize: pane.fontSize
                    selectByMouse: true
                    background: Rectangle {
                        radius: 4
                        border.color: searchBox.activeFocus ? pane.accent : "#42474e"
                        color: "#101115"
                    }
                    onAccepted: if (shelf.count) { shelf.currentIndex = 0; shelf.forceActiveFocus() }
                    Keys.onEscapePressed: pane.stopSearch()
                }
                StudioButton {
                    id: closeSearch
                    anchors.right: parent.right
                    width: parent.height
                    height: width
                    glyph: "close"
                    hint: "关闭搜索"
                    onClicked: pane.stopSearch()
                }
            }
        }

        GridView {
            id: shelf
            objectName: "mediaShelf"
            visible: pane.category < 4
            x: pane.padding
            y: filters.y + (filters.visible ? filters.height : 0) + Math.round((filters.visible ? 0.62 : 1.2) * pane.em)
            width: Math.max(1, section.width - 2 * x + pane.gap)
            height: Math.max(0, section.height - y)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            activeFocusOnTab: true
            ScrollBar.vertical: ThinBar {}
            readonly property int rowGap: Math.round(pane.em * (pane.listMode ? 0.6 : 1.25))
            readonly property int titleHeight: Math.round(pane.em * 1.34)
            readonly property int titleGap: Math.round(pane.em * 0.46)
            readonly property int itemWidth: Math.max(1, cellWidth - pane.gap)
            bottomMargin: count ? -rowGap : 0
            readonly property int coverHeight: {
                if (pane.listMode)
                    return Math.round(pane.em * 3.5)
                const available = (height - rowGap * 2 - 4) / 3 - titleHeight - titleGap
                const ratio = pane.width / Math.max(1, pane.height) < 0.76 ? 1.60 : 1.86
                return Math.max(44, Math.round(Math.max(itemWidth / 2.28,
                                                       Math.min(itemWidth / ratio, available))))
            }
            cellWidth: Math.max(1, Math.floor(width / (pane.listMode ? 1 : 2)))
            cellHeight: coverHeight + rowGap + (pane.listMode ? 0 : titleHeight + titleGap)
            model: pane.assets
            // IDs survive delegate recycling. Always append in shelf order, even for reverse drags.
            property var selection: new Set()
            property string anchorId: ""
            readonly property int selectedCount: selection.size
            readonly property var selectedIds: pane.assets.filter(asset => selection.has(asset.id)).map(asset => asset.id)
            readonly property bool hasOffline: selectedCount > 0 && pane.assets.some(asset => asset.offline && selection.has(asset.id))
            readonly property bool canAppend: selectedCount > 0 && !hasOffline && !studio.busy
                                               && !!studio.activeTrack && !studio.tracks[studio.activeTrack]?.locked

            function clearSelection() {
                selection = new Set()
                anchorId = ""
            }

            function selectCard(index, modifiers) {
                const id = pane.assets[index].id
                const toggle = modifiers & Qt.ControlModifier
                const next = toggle ? new Set(selection) : new Set()
                const anchor = modifiers & Qt.ShiftModifier ? pane.assets.findIndex(asset => asset.id === anchorId) : -1
                if (anchor >= 0) {
                    for (let i = Math.min(anchor, index); i <= Math.max(anchor, index); ++i)
                        next.add(pane.assets[i].id)
                } else {
                    if (next.has(id)) next.delete(id)
                    else next.add(id)
                    anchorId = id
                }
                selection = next
                if (next.size === 1 && !next.has(id))
                    currentIndex = pane.assets.findIndex(asset => next.has(asset.id))
            }

            function appendSelection() {
                if (canAppend)
                    studio.appendAssets(selectedIds, studio.activeTrack, pane.audioOnly)
            }

            onModelChanged: {
                if (marquee?.pressed) marquee.cancel()
                clearSelection()
                positionViewAtBeginning()
            }
            Keys.onShortcutOverride: event => {
                if (event.key === Qt.Key_Escape && (ghost.Drag.active || marquee.pressed || selectedCount))
                    event.accepted = true
            }
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Escape) {
                    if (ghost.Drag.active) ghost.cancel()
                    else if (marquee.pressed) marquee.cancel()
                    else clearSelection()
                    event.accepted = true
                } else if (event.matches(StandardKey.SelectAll)) {
                    selection = new Set(pane.assets.map(asset => asset.id))
                    anchorId = pane.assets[0]?.id || ""
                    event.accepted = true
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    const asset = pane.assets[currentIndex]
                    if (event.modifiers & Qt.ControlModifier) {
                        if (selectedCount > 1) appendSelection()
                        else pane.append(asset)
                    } else {
                        if (asset) selectCard(currentIndex, Qt.NoModifier)
                        pane.preview(asset)
                    }
                    event.accepted = true
                }
            }

            // Only empty space starts a marquee. Cards and their buttons keep their own grabs.
            MouseArea {
                id: marquee
                parent: shelf.contentItem
                z: -1
                y: shelf.contentY
                width: shelf.width
                height: shelf.height
                preventStealing: true
                property point origin
                property var previous: null
                property bool toggle: false
                property bool extend: false
                readonly property real scroll: shelf.contentY - shelf.originY
                readonly property real minX: Math.min(origin.x, mouseX)
                readonly property real maxX: Math.max(origin.x, mouseX)
                readonly property real minY: Math.min(origin.y, mouseY + scroll)
                readonly property real maxY: Math.max(origin.y, mouseY + scroll)
                readonly property bool dragging: previous !== null && (maxX - minX >= 4 || maxY - minY >= 4)

                function cancel() {
                    if (previous !== null) shelf.selection = previous
                    previous = null
                }

                function updateSelection() {
                    if (previous === null) return
                    const next = extend || toggle ? new Set(previous) : new Set()
                    if (dragging) {
                        // Use content coordinates so offscreen rows remain selected as the view scrolls.
                        const columns = pane.listMode ? 1 : 2
                        const first = Math.max(0, Math.floor(minY / shelf.cellHeight)) * columns
                        const end = Math.min(shelf.count, Math.ceil(maxY / shelf.cellHeight) * columns)
                        for (let i = first; i < end; ++i) {
                            const x = (i % columns) * shelf.cellWidth
                            const y = Math.floor(i / columns) * shelf.cellHeight
                            if (maxX < x || minX > x + shelf.itemWidth || minY > y + shelf.cellHeight - shelf.rowGap)
                                continue
                            const id = pane.assets[i].id
                            if (toggle && next.has(id)) next.delete(id)
                            else next.add(id)
                        }
                    }
                    shelf.selection = next
                }

                onPressed: function(mouse) {
                    shelf.forceActiveFocus(Qt.MouseFocusReason)
                    origin = Qt.point(mouse.x, mouse.y + scroll)
                    toggle = !!(mouse.modifiers & Qt.ControlModifier)
                    extend = !!(mouse.modifiers & Qt.ShiftModifier)
                    previous = shelf.selection
                }
                onPositionChanged: updateSelection()
                onScrollChanged: if (pressed) updateSelection()
                onReleased: {
                    if (previous === null) return
                    updateSelection()
                    previous = null
                    shelf.anchorId = shelf.selectedIds[0] || ""
                    if (shelf.selectedCount === 1)
                        shelf.currentIndex = pane.assets.findIndex(asset => asset.id === shelf.anchorId)
                }
                onCanceled: cancel()
                Timer {
                    interval: 30
                    repeat: true
                    running: marquee.dragging && (marquee.mouseY < 10 || marquee.mouseY > shelf.height - 10)
                    onTriggered: {
                        const limit = Math.max(0, shelf.contentHeight + shelf.bottomMargin - shelf.height)
                        const step = marquee.mouseY < 10 ? -12 : 12
                        shelf.contentY = shelf.originY + Math.max(0, Math.min(limit, marquee.scroll + step))
                    }
                }
            }
            Rectangle {
                parent: shelf
                z: 3
                visible: marquee.dragging
                x: marquee.minX
                y: marquee.minY - marquee.scroll
                width: marquee.maxX - marquee.minX
                height: marquee.maxY - marquee.minY
                color: "#2855ebd2"
                border.color: pane.accent
            }

            delegate: Item {
                id: card
                objectName: "assetCard_" + modelData.id
                required property int index
                required property var modelData
                readonly property bool audio: modelData.kind === "audio"
                readonly property string lane: studio.activeTrack
                readonly property string icon: audio ? "music" : modelData.kind === "image" ? "image" : "film"
                readonly property bool selected: shelf.selection.has(modelData.id)
                readonly property bool usable: !modelData.offline && !studio.busy
                readonly property bool hot: over.hovered || (shelf.activeFocus && shelf.currentIndex === index)
                width: shelf.itemWidth
                height: shelf.cellHeight - shelf.rowGap

                HoverHandler { id: over }

                Rectangle {
                    id: cover
                    width: pane.listMode ? Math.round(height * 1.7) : parent.width
                    height: shelf.coverHeight
                    radius: 6
                    color: card.audio ? "#183733" : "#111317"
                    clip: true

                    FramePreview {
                        id: preview
                        objectName: "thumbnail_" + card.modelData.id
                        anchors.fill: parent
                        poster: card.modelData.offline || card.audio ? "" : card.modelData.thumb
                        assetId: card.modelData.id
                        readonly property bool skimming: card.usable && card.modelData.kind === "video"
                            && cardMouse.containsMouse && !cardMouse.pressed && !ghost.Drag.active && !marquee.pressed
                            && cardMouse.mouseX < width && cardMouse.mouseY < height && !studio.playing
                        frameNumber: skimming ? Math.min(card.modelData.frames - 1,
                            Math.floor(cardMouse.mouseX / Math.max(1, width) * card.modelData.frames)) : -1
                        sourceSize.width: 384
                        smooth: true
                    }
                    Glyph {
                        visible: preview.status !== Image.Ready
                        name: card.icon
                        color: card.audio ? pane.accent : pane.subdued
                        anchors.centerIn: parent
                        width: Math.min(30, Math.round(parent.height * 0.45))
                        height: width
                    }
                    Rectangle {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 4
                        width: stamp.implicitWidth + 6
                        height: stamp.implicitHeight + 2
                        radius: 4
                        color: "#cc000000"
                        Text {
                            id: stamp
                            anchors.centerIn: parent
                            text: preview.skimming ? studio.timecode(preview.frameNumber) : pane.durationText(card.modelData)
                            color: card.modelData.offline ? "#ffac9c" : "#e8e9eb"
                            font.pixelSize: Math.round(pane.em * (pane.listMode ? 0.81 : 0.91))
                        }
                    }
                    Rectangle {
                        visible: preview.skimming
                        width: 2
                        x: Math.max(0, Math.min(parent.width - width, cardMouse.mouseX))
                        height: parent.height
                        color: pane.accent
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -5
                        color: "transparent"
                        radius: 11
                        border.color: pane.panel
                        border.width: 5
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: card.selected || card.hot
                        radius: 6
                        color: "transparent"
                        border.width: 2
                        border.color: card.selected ? pane.accent : "#858c95"
                    }
                }

                Item {
                    id: caption
                    x: pane.listMode ? cover.width + pane.gap : 0
                    y: pane.listMode ? 1 : cover.height + shelf.titleGap
                    width: Math.max(1, parent.width - x - (pane.listMode ? pane.buttonHeight : 0))
                    height: shelf.titleHeight
                    Glyph {
                        id: typeIcon
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.round(pane.em * 1.23)
                        height: width
                        name: card.icon
                        color: card.selected ? pane.accent : "#e8e9eb"
                    }
                    Text {
                        anchors.left: typeIcon.right
                        anchors.leftMargin: Math.round(pane.em * 0.36)
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: card.modelData.name
                        textFormat: Text.PlainText
                        color: card.selected ? pane.accent : "#e8e9eb"
                        elide: Text.ElideMiddle
                        font.pixelSize: Math.round(pane.em * 0.91)
                    }
                }
                Text {
                    visible: pane.listMode
                    x: caption.x
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 2
                    width: caption.width
                    text: (card.audio ? "音频" : card.modelData.kind === "image" ? "图片" : "视频")
                          + (card.modelData.used ? "  ·  正在使用" : "")
                    elide: Text.ElideRight
                    font.pixelSize: Math.round(pane.em * 0.85)
                    color: pane.subdued
                }

                MouseArea {
                    id: cardMouse
                    anchors.fill: parent
                    hoverEnabled: card.modelData.kind === "video"
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    preventStealing: true
                    cursorShape: card.usable ? Qt.PointingHandCursor : Qt.ArrowCursor
                    property point origin
                    property bool moved: false
                    Accessible.name: card.modelData.name
                    Accessible.role: Accessible.ListItem
                    Accessible.onPressAction: pane.preview(card.modelData)
                    onPressed: function(mouse) {
                        shelf.currentIndex = card.index
                        shelf.forceActiveFocus(Qt.MouseFocusReason)
                        if (mouse.button === Qt.RightButton) {
                            mediaMenu.asset = card.modelData
                            mediaMenu.track = card.lane
                            mediaMenu.popup()
                            return
                        }
                        origin = Qt.point(mouse.x, mouse.y)
                        moved = false
                    }
                    onPositionChanged: function(mouse) {
                        if (!(pressedButtons & Qt.LeftButton) || !card.usable)
                            return
                        const pt = mapToItem(ghost.parent, mouse.x, mouse.y)
                        if (!moved && Math.hypot(mouse.x - origin.x, mouse.y - origin.y) >= 6) {
                            moved = true
                            ghost.begin(card.modelData, pt)
                        } else if (ghost.Drag.active) {
                            ghost.moveTo(pt)
                        }
                    }
                    onReleased: function(mouse) {
                        if (ghost.Drag.active)
                            ghost.finish(mapToItem(ghost.parent, mouse.x, mouse.y))
                    }
                    onCanceled: ghost.cancel()
                    onClicked: function(mouse) {
                        if (mouse.button !== Qt.LeftButton || moved) return
                        shelf.selectCard(card.index, mouse.modifiers)
                        if (!(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                            pane.preview(card.modelData)
                    }
                    onDoubleClicked: function(mouse) {
                        if (mouse.button !== Qt.LeftButton || (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) return
                        mouse.accepted = true
                        pane.append(card.modelData)
                    }
                    ToolTip.visible: over.hovered && !pressed && !add.hovered && !ghost.Drag.active
                    ToolTip.delay: 750
                    ToolTip.text: card.modelData.name + (card.modelData.keywords.length ? "\n" + card.modelData.keywords.join(" · ") : "")
                                   + (card.modelData.offline ? " · 离线，右键重新链接"
                                   : (card.modelData.kind === "video" ? "\n左右滑动速览" : "")
                                     + "\n单击预览 · 双击或 Ctrl+Enter 添加到 " + studio.trackLabel(card.lane))
                                   + "\n从空白处框选 · Ctrl 多选 · Shift 连选"
                }
                StudioButton {
                    id: favoriteButton
                    objectName: "favorite_" + card.modelData.id
                    visible: (card.modelData.favorite || over.hovered || hovered) && !ghost.Drag.active
                    enabled: !studio.busy
                    x: 4
                    y: 4
                    width: Math.round(pane.em * 1.65)
                    height: width
                    glyph: "star"
                    hint: card.modelData.favorite ? "取消收藏" : "收藏素材"
                    iconSize: Math.round(pane.em * 1.13)
                    ink: card.modelData.favorite ? "#ffd36c" : "#edf0f3"
                    background: Rectangle { radius: 4; color: "#ba101216" }
                    onClicked: studio.organizeAsset(card.modelData.id, card.modelData.bin,
                        card.modelData.keywords.join(","), !card.modelData.favorite)
                }
                StudioButton {
                    id: add
                    visible: (over.hovered || hovered) && !ghost.Drag.active && !card.modelData.offline
                    enabled: card.usable && !!card.lane && !studio.tracks[card.lane]?.locked
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: pane.listMode ? 0 : 5
                    width: Math.round(pane.em * 1.8)
                    height: width
                    iconSize: Math.round(pane.em * 1.25)
                    glyph: "plus"
                    primary: true
                    hint: "添加到 " + studio.trackLabel(card.lane)
                    onClicked: pane.append(card.modelData)
                }
            }
        }

        Menu {
            id: mediaMenu
            objectName: "assetContextMenu"
            property var asset: ({})
            property string track: ""
            width: 216
            palette.window: "#27292f"
            palette.button: "#27292f"
            palette.text: "#e8e9eb"
            palette.windowText: "#e8e9eb"
            palette.buttonText: "#e8e9eb"
            palette.highlight: "#20413e"
            palette.highlightedText: pane.accent
            MenuItem {
                text: "预览素材"
                enabled: !mediaMenu.asset.offline && !studio.busy
                onTriggered: pane.preview(mediaMenu.asset)
            }
            MenuItem {
                text: "追加到 " + studio.trackLabel(mediaMenu.track)
                enabled: !mediaMenu.asset.offline && !studio.busy && !!mediaMenu.track && !studio.tracks[mediaMenu.track]?.locked
                onTriggered: pane.append(mediaMenu.asset)
            }
            Menu {
                id: placeMenu
                title: "放到播放头所在位置"
                enabled: !studio.busy && !mediaMenu.asset.offline
                width: 184
                height: Math.min(implicitHeight, 380)
                palette: mediaMenu.palette
                Instantiator {
                    model: studio.trackOrder
                    delegate: MenuItem {
                        required property string modelData
                        text: studio.trackLabel(modelData)
                        enabled: !studio.tracks[modelData]?.locked
                        onTriggered: studio.addAsset(mediaMenu.asset.id, modelData, studio.frame)
                    }
                    onObjectAdded: (index, object) => placeMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => placeMenu.removeItem(object)
                }
            }
            MenuItem {
                text: "在播放头添加画中画"
                enabled: !studio.busy && mediaMenu.asset.kind !== "audio" && !mediaMenu.asset.offline &&
                         studio.trackOrder.length > 0
                onTriggered: studio.addPictureInPicture(mediaMenu.asset.id)
            }
            MenuItem {
                text: "只添加声音到 " + studio.trackLabel(studio.activeTrack)
                enabled: !studio.busy && !!mediaMenu.asset.audio && !mediaMenu.asset.offline && !!studio.activeTrack && !studio.tracks[studio.activeTrack]?.locked
                onTriggered: studio.addAsset(mediaMenu.asset.id, studio.activeTrack, studio.frame, true)
            }
            MenuSeparator {}
            MenuItem {
                objectName: "organizeAssetAction"
                text: "整理素材与关键词…"
                enabled: !studio.busy
                onTriggered: pane.organizeRequested(mediaMenu.asset)
            }
            MenuItem {
                text: mediaMenu.asset.favorite ? "取消收藏" : "加入收藏"
                enabled: !studio.busy
                onTriggered: studio.organizeAsset(mediaMenu.asset.id, mediaMenu.asset.bin,
                    mediaMenu.asset.keywords.join(","), !mediaMenu.asset.favorite)
            }
            MenuItem { text: "打开所在文件夹"; onTriggered: studio.revealAsset(mediaMenu.asset.id) }
            MenuItem {
                text: "重新链接素材…"
                enabled: !studio.busy
                onTriggered: pane.relinkRequested(mediaMenu.asset.id, mediaMenu.asset.name)
            }
            MenuItem {
                text: mediaMenu.asset.used ? "时间线正在使用" : "从项目移除，保留原文件"
                enabled: !studio.busy && !mediaMenu.asset.used
                onTriggered: studio.removeAsset(mediaMenu.asset.id)
            }
        }

        Text {
            visible: pane.category < 4 && !shelf.count && !pane.market
            anchors.centerIn: shelf
            width: shelf.width - pane.gap
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: pane.fontSize
            color: pane.subdued
            text: pane.query ? "没有匹配的素材"
                  : pane.category === 0 && pane.libraryTab === 2 ? "点击素材上的星标加入收藏"
                  : pane.category === 0 && pane.libraryTab === 1 ? "暂无在用素材"
                  : pane.activeBin ? "导入素材到此文件夹\n或在素材右键菜单中选择整理素材"
                  : pane.group === "cloud" ? "选择本机云盘同步文件夹"
                  : pane.category === 2 ? "暂无音乐" : pane.category === 3 ? "暂无音效" : "暂无素材"
        }

        Flickable {
            id: choices
            visible: pane.category >= 4
            anchors.top: heading.bottom
            anchors.bottom: parent.bottom
            width: parent.width
            contentWidth: width
            contentHeight: optionGrid.y + optionGrid.height + pane.padding
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            clip: true
            ScrollBar.vertical: ThinBar {}
            readonly property string presetGroup: ["", "", "", "", "", "transition", "effect",
                                                        "lut", "", "template"][pane.category]
            readonly property bool canWrite: !studio.busy && !!studio.activeTrack && !studio.tracks[studio.activeTrack]?.locked
            readonly property bool canOverlay: !studio.busy && studio.trackOrder.length > 0
            readonly property var options: {
                switch (pane.category) {
                case 4:
                    return [["序章"], ["第一幕"], ["未完待续"], ["全剧终"]]
                case 5:
                    return [["none", "直接切换"], ["fade", "淡入淡出", "#37474e", "#162832"],
                            ["wipe", "擦除", "#415665", "#234645"], ["white", "闪白", "#566173", "#879296"]]
                case 6:
                    return [["none", "原始"], ["vignette", "暗角", "#554838", "#141921"],
                            ["punch", "冲击", "#784653", "#38305d"], ["mist", "柔雾", "#4e5d73", "#708987"],
                            ["mono", "黑白", "#545454", "#181818"]]
                case 7:
                    return [["none", "原色"], ["cinema", "电影", "#165b72", "#694933"],
                            ["warm", "暖调", "#904938", "#9a7036"], ["cool", "冷调", "#296d74", "#273660"],
                            ["mono", "黑白", "#545454", "#181818"], ["vintage", "复古", "#7f5940", "#5c5537"]]
                case 8:
                    return [["★"], ["♥"], ["♪"], ["◆"], ["●"], ["▲"], ["→"], ["※"], ["！"]]
                case 9:
                    return [["travel", "旅行纪行", "#267767", "#2f4f76"],
                            ["drama", "戏剧光影", "#673e57", "#222031"],
                            ["memory", "旧日回忆", "#7f5940", "#474543"],
                            ["clean", "清除预设", "#557374", "#21405a"]]
                default:
                    return []
                }
            }

            onOptionsChanged: contentY = 0

            Row {
                id: newCaption
                visible: pane.category === 4
                x: pane.padding
                y: pane.padding
                width: choices.width - 2 * x
                spacing: pane.gap
                Action {
                    width: (newCaption.width - pane.gap) / 2
                    text: "添加字幕"
                    glyph: width > 110 ? "text" : ""
                    enabled: choices.canWrite
                    onClicked: pane.captionRequested()
                }
                Action {
                    width: (newCaption.width - pane.gap) / 2
                    text: "导入 SRT"
                    glyph: width > 110 ? "importMedia" : ""
                    enabled: choices.canWrite
                    hint: "保留文件原时间码，添加到" + studio.trackLabel(studio.activeTrack)
                    onClicked: pane.importSubtitlesRequested()
                }
            }
            Item {
                id: titleBox
                x: pane.padding
                y: newCaption.y + newCaption.height + pane.gap
                width: newCaption.width
                height: pane.buttonHeight
                visible: pane.category === 4
                TextField {
                    id: input
                    width: parent.width - addTitle.width - pane.gap
                    height: parent.height
                    color: "#e8e9eb"
                    placeholderTextColor: pane.subdued
                    placeholderText: "输入标题"
                    font.pixelSize: pane.fontSize
                    selectionColor: pane.accent
                    selectedTextColor: "#101c1b"
                    selectByMouse: true
                    background: Rectangle {
                        color: "#14161a"
                        radius: 4
                        border.color: input.activeFocus ? pane.accent : "#393c42"
                    }
                    onAccepted: if (addTitle.enabled) addTitle.click()
                }
                StudioButton {
                    id: addTitle
                    anchors.right: parent.right
                    width: height
                    height: parent.height
                    glyph: "plus"
                    primary: true
                    hint: "添加标题"
                    enabled: choices.canWrite && input.text.trim().length > 0
                    onClicked: {
                        studio.addCaption(input.text.trim())
                        input.clear()
                    }
                }
            }

            Grid {
                id: optionGrid
                x: pane.padding
                y: titleBox.visible ? titleBox.y + titleBox.height + pane.gap : pane.padding
                columns: pane.category === 8 ? 3 : 2
                spacing: pane.gap

                Repeater {
                    model: choices.options
                    delegate: Button {
                        id: option
                        required property var modelData
                        readonly property string key: modelData[0]
                        readonly property bool sticker: pane.category === 8
                        readonly property bool textOption: pane.category === 4
                        readonly property bool applied: !!choices.presetGroup && pane.canApply
                                                   && (pane.selectedClip.settings?.[choices.presetGroup]
                                                       ?? "none") === key
                        width: Math.max(1, Math.floor((choices.width - pane.padding * 2
                                     - optionGrid.spacing * (optionGrid.columns - 1)) / optionGrid.columns))
                        height: Math.round(pane.em * (textOption ? 3.7 : 5.6))
                        hoverEnabled: true
                        enabled: textOption ? choices.canWrite : sticker ? choices.canOverlay : pane.canApply
                        opacity: enabled ? 1 : 0.55
                        text: modelData[1] || key
                        font.pixelSize: pane.fontSize
                        background: Rectangle {
                            radius: 5
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: option.modelData[2] || "#32353b" }
                                GradientStop { position: 1; color: option.modelData[3] || "#272a2f" }
                            }
                            border.width: option.applied ? 2 : 1
                            border.color: option.applied || option.hovered || option.visualFocus
                                          ? pane.accent : "transparent"
                        }
                        contentItem: Column {
                            spacing: 4
                            topPadding: Math.max(0, (height - label.implicitHeight
                                                     - (symbol.visible ? symbol.height + spacing : 0)) / 2)
                            Glyph {
                                id: symbol
                                visible: !option.sticker && !option.textOption
                                width: Math.round(pane.em * 1.5)
                                height: width
                                name: option.applied ? "check" : pane.icons[pane.category]
                                anchors.horizontalCenter: parent.horizontalCenter
                                color: option.applied ? pane.accent : "#e8e9eb"
                            }
                            Text {
                                id: label
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                color: option.sticker ? "#ffc94c" : "#f3f4f6"
                                text: option.text
                                font.family: option.sticker ? "Segoe UI Symbol" : option.font.family
                                font.pixelSize: option.sticker ? Math.round(2.1 * pane.em) : pane.fontSize
                                elide: Text.ElideRight
                            }
                        }
                        onClicked: {
                            if (textOption)
                                studio.addCaption(key)
                            else if (sticker)
                                studio.addSticker(key)
                            else
                                studio.applyPreset(choices.presetGroup, key)
                        }
                    }
                }
            }
        }
    }

    DropArea {
        id: incoming
        anchors.fill: parent
        enabled: !studio.busy
        onEntered: function(drag) {
            drag.accepted = drag.hasUrls
        }
        onDropped: function(drop) {
            if (!drop.hasUrls)
                return
            drop.acceptProposedAction()
            if (pane.market || pane.category >= 4) {
                pane.libraryTab = 0
                pane.showCategory(0)
            }
            studio.importFiles(drop.urls, pane.group, pane.activeBin)
        }
        Rectangle {
            anchors.fill: parent
            visible: incoming.containsDrag
            color: "#2455ebd2"
            border.color: pane.accent
            border.width: 2
            radius: 5
        }
    }

    // The drag source lives outside the scrolling grid and survives a model
    // refresh when dropping the asset changes the project's used flags.
    Rectangle {
        id: ghost
        parent: pane.Window.window?.contentItem || pane
        z: 10000
        visible: Drag.active
        width: Math.round(pane.em * 9)
        height: Math.round(width * 0.56)
        color: "#203b39"
        radius: 5
        opacity: 0.9
        property string assetKey: ""
        property url thumbnail
        Drag.keys: ["studioAsset"]
        Drag.source: ghost
        Drag.hotSpot.x: Math.round(width / 2)
        Drag.hotSpot.y: Math.round(height / 2)
        Drag.supportedActions: Qt.CopyAction
        Drag.proposedAction: Qt.CopyAction

        function moveTo(pt) {
            x = Math.round(pt.x - Drag.hotSpot.x)
            y = Math.round(pt.y - Drag.hotSpot.y)
        }

        function begin(asset, pt) {
            assetKey = asset.id
            thumbnail = asset.thumb
            moveTo(pt)
            Drag.active = true
        }

        function cancel() {
            if (Drag.active)
                Drag.cancel()
        }

        function finish(pt) {
            moveTo(pt)
            Drag.drop()
        }

        Image {
            id: dragImage
            anchors.fill: parent
            anchors.margins: 2
            source: ghost.thumbnail
            sourceSize.width: 384
            fillMode: Image.PreserveAspectCrop
            clip: true
        }
        Glyph {
            visible: dragImage.status !== Image.Ready
            anchors.centerIn: parent
            name: "music"
            color: pane.accent
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.color: pane.accent
            border.width: 2
            radius: 5
        }
    }
}
