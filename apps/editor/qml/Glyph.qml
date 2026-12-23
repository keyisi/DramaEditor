import QtQuick
import QtQuick.Shapes

Item {
    id: glyph
    property string name
    property color color: "#e6e8eb"
    // Keep strokes legible when an icon is smaller than its 24-unit view box.
    property real stroke: Math.max(1.8, 27 / Math.max(12, Math.min(width, height)))
    implicitWidth: 18
    implicitHeight: 18

    readonly property var paths: ({
        film: "M3 3H21V21H3ZM7 3V21M17 3V21M3 8H7M3 16H7M17 8H21M17 16H21M7 12H17",
        folder: "M2 6V4H9L12 7H22V20H2ZM2 10H22",
        music: "M9 17V5L21 3V15M9 17A3 3 0 1 1 8 15M21 15A3 3 0 1 1 20 13",
        audio: "M3 10V14M7 6V18M12 2V22M17 6V18M21 10V14",
        text: "M4 7V4H20V7M12 4V20M8 20H16",
        transition: "M2 5L22 19V5L2 19Z",
        star: "M12 2L15 9L22 9L17 14L19 22L12 18L5 22L7 14L2 9L9 9Z",
        filter: "M12 2A7 7 0 1 0 12 16A7 7 0 1 0 12 2M8 9A6 6 0 1 0 16 9",
        sticker: "M20 15A9 9 0 1 0 15 20ZM7 12Q10 18 15 13M15 20V15H20M8 9H8.1M14 9H14.1",
        grid: "M3 3H10V10H3ZM14 3H21V10H14ZM3 14H10V21H3ZM14 14H21V21H14Z",
        list: "M3 5H5M3 12H5M3 19H5M9 5H21M9 12H21M9 19H21",
        undo: "M9 4L3 10L9 16M3 10H14Q21 10 21 19",
        redo: "M15 4L21 10L15 16M21 10H10Q3 10 3 19",
        save: "M6 18A5 5 0 0 1 6 8A7 7 0 0 1 19 9A5 5 0 0 1 18 18H6M9 13L11 15L15 11",
        sliders: "M3 6H9M13 6H21M3 17H13M17 17H21M9 4H13V8H9ZM13 15H17V19H13Z",
        bell: "M5 10A7 7 0 0 1 19 10V14L21 17V18H3V17L5 14ZM10 21Q12 23 14 21M12 2V3",
        settings: "M10 2H14L15 5L17 6L20 5L22 9L20 11V13L22 15L20 19L17 18L15 19L14 22H10L9 19L7 18L4 19L2 15L4 13V11L2 9L4 5L7 6L9 5ZM8.5 12A3.5 3.5 0 1 0 15.5 12A3.5 3.5 0 1 0 8.5 12",
        help: "M3 12A9 9 0 1 0 21 12A9 9 0 1 0 3 12M9 9Q12 4 15 9Q15 11 12 13V14M12 17H12.1",
        export: "M4 14V21H20V14M12 16V3M6 9L12 3L18 9",
        importMedia: "M4 14V21H20V14M12 16V3M6 10L12 16L18 10",
        camera: "M2 7H7L9 4H15L17 7H22V20H2ZM8 13A4 4 0 1 0 16 13A4 4 0 1 0 8 13",
        start: "M5 5V19M19 5L8 12L19 19Z",
        back: "M5 5V19M18 5L10 12L18 19",
        play: "M6 3L21 12L6 21Z",
        pause: "M6 4H10V20H6ZM15 4H19V20H15Z",
        next: "M19 5V19M6 5L14 12L6 19",
        end: "M19 5V19M5 5L16 12L5 19Z",
        fit: "M9 4H4V9M15 4H20V9M4 15V20H9M15 20H20V15",
        exitFit: "M4 9H9V4M15 4V9H20M4 15H9V20M15 20V15H20",
        volume: "M3 9H7L12 4V20L7 15H3ZM16 8Q21 12 16 16M19 5Q26 12 19 19",
        mute: "M3 9H7L12 4V20L7 15H3ZM16 9L22 15M22 9L16 15",
        reset: "M4 10A8 8 0 1 1 6 18M4 4V10H10",
        pointer: "M4 2L20 13L13 14L9 21Z",
        scissors: "M3 5A3 3 0 1 1 9 5A3 3 0 1 1 3 5M3 19A3 3 0 1 1 9 19A3 3 0 1 1 3 19M8 7L21 20M8 17L21 4",
        split: "M12 2V22M8 6H3V18H8M16 6H21V18H16",
        trimLeft: "M10 3V21M10 6H21V18H10M3 9L6 12L3 15",
        trimRight: "M14 3V21M14 6H3V18H14M21 9L18 12L21 15",
        snap: "M3 5H9V13A3 3 0 0 0 15 13V5H21V13A9 9 0 0 1 3 13ZM3 10H9M15 10H21",
        marker: "M5 3H19V21L12 16L5 21ZM9 9H15M12 6V12",
        rulerMarker: "M4 2H20V14L12 22L4 14Z",
        speed: "M4 19A10 10 0 1 1 20 19H4ZM12 14L17 9M6 13H7M8 8L9 9M12 6V7M17 13H18",
        freeze: "M2 5H22V19H2ZM9 9V15M15 9V15",
        reverse: "M12 5L2 12L12 19ZM22 5L12 12L22 19Z",
        mirror: "M12 2V5M12 8V11M12 14V17M12 20V22M8 5L2 19H8ZM16 5L22 19H16Z",
        layers: "M2 7L12 2L22 7L12 12ZM2 12L12 17L22 12M2 17L12 22L22 17",
        copy: "M8 8H21V21H8ZM4 15H3V3H15V4",
        delete: "M3 6H21M9 6V3H15V6M6 6L7 21H17L18 6M10 10V17M14 10V17",
        crop: "M6 2V18H22M2 6H18V22",
        link: "M10 8L13 5A5 5 0 0 1 20 12L16 16M14 16L11 19A5 5 0 0 1 4 12L8 8M8 16L16 8",
        lock: "M5 10H19V21H5ZM8 10V7A4 4 0 0 1 16 7V10",
        unlock: "M5 10H19V21H5ZM8 10V7A4 4 0 0 1 16 7",
        eye: "M2 12Q12 -3 22 12Q12 27 2 12ZM9 12A3 3 0 1 0 15 12A3 3 0 1 0 9 12",
        hidden: "M3 3L21 21M9 5Q16 3 22 12L19 16M15 19Q8 21 2 12L5 8",
        plus: "M12 4V20M4 12H20",
        minus: "M4 12H20",
        check: "M4 12L10 18L21 6",
        close: "M5 5L19 19M19 5L5 19",
        down: "M5 9L12 16L19 9",
        left: "M15 5L8 12L15 19",
        right: "M9 5L16 12L9 19",
        image: "M3 4H21V20H3ZM3 17L9 11L13 15L16 12L21 17M15 8H16",
        cloud: "M6 18A5 5 0 0 1 6 8A7 7 0 0 1 19 9A5 5 0 0 1 18 18H6",
        search: "M3 10A7 7 0 1 0 17 10A7 7 0 1 0 3 10M15 15L21 21"
    })

    Shape {
        // Analytic edge coverage on GPU backends, including fractional DPI.
        // Qt keeps its antialiased painter path on the software backend.
        preferredRendererType: Shape.CurveRenderer
        anchors.centerIn: parent
        width: 24
        height: 24
        scale: Math.min(glyph.width, glyph.height) / 24
        antialiasing: true
        ShapePath {
            strokeColor: glyph.name === "rulerMarker" ? "#362409" : glyph.color
            strokeWidth: glyph.stroke
            fillColor: glyph.name === "play" || glyph.name === "pause" || glyph.name === "rulerMarker"
                       ? glyph.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: glyph.paths[glyph.name] ?? "" }
        }
    }
}
