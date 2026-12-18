import QtQuick 1.1

// Small rounded toggle/button for the settings bar.
Rectangle {
    id: chip
    property alias text: beschriftung.text
    property bool gewaehlt: false
    property int breite: 84
    signal geklickt

    width: breite
    height: 52
    radius: 10
    color: maus.pressed ? "#b02a1d" : (gewaehlt ? "#d0e8412f" : "#99000000")
    border.width: 2
    border.color: gewaehlt ? "white" : "#80ffffff"

    Text {
        id: beschriftung
        anchors.centerIn: parent
        color: "white"
        font.pixelSize: 21
    }
    MouseArea {
        id: maus
        anchors.fill: parent
        onClicked: chip.geklickt()
    }
}
