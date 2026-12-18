// Diagnosis: Nokia's own QML Camera element, nothing of ours.
// Start with: /opt/nachtkamera/bin/nachtkamera --test
import QtQuick 1.1
import QtMultimediaKit 1.1

Rectangle {
    width: 854; height: 480; color: "black"
    Camera {
        id: cam
        anchors.fill: parent
        onError: console.log("TEST Kamerafehler " + error + ": " + errorString)
        onCameraStateChanged: console.log("TEST cameraState " + cameraState)
    }
    Text {
        anchors { top: parent.top; horizontalCenter: parent.horizontalCenter; topMargin: 10 }
        color: "yellow"; font.pixelSize: 22
        text: "Nokia-Kamera-Element: Zustand " + cam.cameraState + "  " + cam.errorString
    }
    Timer {
        interval: 1000; repeat: true; running: true
        onTriggered: console.log("TEST cameraState " + cam.cameraState + " iso " + cam.iso)
    }
}
