import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: pane

    signal chooseFfmpeg()

    color: "#1a222a"
    border.color: "#2b3640"
    radius: 5

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            color: "#212b34"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                Text {
                    text: "任务"
                    color: "#e6e8ec"
                    font.pixelSize: 12
                    font.bold: true
                }
                Item { Layout.fillWidth: true }
                Text {
                    text: (editor.importBusy || editor.exportBusy) ? "1 进行中" : "0 进行中"
                    color: "#a0afba"
                    font.pixelSize: 10
                }
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            text: [editor.importStatus, editor.exportStatus].filter(status => status).join("\n") ||
                  "暂无导入或导出任务"
            color: "#a0afba"
            font.pixelSize: 11
            wrapMode: Text.Wrap
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: "#2b3640"
        }

        Button {
            id: ffmpegButton
            Layout.alignment: Qt.AlignLeft
            Layout.margins: 8
            implicitHeight: 24
            leftPadding: 9
            rightPadding: 9
            text: "选择 FFmpeg"
            enabled: !editor.exportBusy && !editor.importBusy
            onClicked: pane.chooseFfmpeg()

            contentItem: Text {
                text: ffmpegButton.text
                color: ffmpegButton.enabled ? "#e1e9ee" : "#77838d"
                font.pixelSize: 11
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            background: Rectangle {
                radius: 4
                color: ffmpegButton.enabled && ffmpegButton.hovered ? "#303e4b" : "#222c35"
                border.color: ffmpegButton.visualFocus ? "#78e3b8" : "#35434e"
            }
        }
    }
}
