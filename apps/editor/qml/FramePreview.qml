import QtQuick

Image {
    id: view
    required property url poster
    required property string assetId
    required property int frameNumber
    property int requested: -1
    readonly property bool usingFrame: requested >= 0 && assetId.length > 0

    source: usingFrame ? "image://studioframes/" + assetId + "/" + requested : poster
    asynchronous: true
    retainWhileLoading: true
    cache: !usingFrame
    fillMode: Image.PreserveAspectCrop
    clip: true

    // Give the poster priority. Take the newest position at each tick instead
    // of queueing decodes for every pixel of a mouse drag or zoom.
    function requestLatest() {
        if (frameNumber < 0 || !visible || !assetId) {
            timer.stop()
            requested = -1
        } else if (frameNumber !== requested && !timer.running && status !== Image.Loading) {
            timer.start()
        }
    }
    onFrameNumberChanged: requestLatest()
    onVisibleChanged: requestLatest()
    onAssetIdChanged: {
        requested = -1
        requestLatest()
    }
    onStatusChanged: requestLatest()
    Component.onCompleted: requestLatest()
    Timer {
        id: timer
        interval: 85
        onTriggered: view.requested = view.frameNumber
    }
}
