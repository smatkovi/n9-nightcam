// Night camera for the N9: viewfinder (4:3, centred), modes on the left,
// shutter and last picture on the right, mode settings at the bottom.
import QtQuick 1.1
import com.nokia.meego 1.0
import Nachtkamera 1.0

Rectangle {
    id: wurzel
    width: 854
    height: 480
    color: "black"

    property variant modusNamen: ["Auto", "Sport", "Sport\nNacht", "Nacht"]
    property variant modusHilfe: [
        "Automatik",
        "Kurze Belichtung für Bewegtes, z. B. aus dem Zug",
        "1/" + kam.zeitNenner + " s, danach aufgehellt und entrauscht",
        kam.bilderProFoto + " Bilder werden übereinandergelegt. "
            + (kam.ausDerHand ? "Aus der Hand: kurze Einzelbilder, möglichst ruhig halten."
                              : "Handy ruhig auflegen.")
    ]

    Kamera {
        id: kam
        anchors.fill: parent
        aktiv: Qt.application.active
    }

    // where the focus frame sits; the shutter focuses the centre
    property real fokusX: width / 2
    property real fokusY: height / 2

    // Tap on the picture: focus there
    MouseArea {
        anchors.fill: parent
        onClicked: {
            if (kam.beschaeftigt)
                return
            wurzel.fokusX = mouse.x
            wurzel.fokusY = mouse.y
            kam.fokussieren(mouse.x, mouse.y)
        }
    }

    Rectangle {
        x: Math.max(0, Math.min(wurzel.width - width, wurzel.fokusX - width / 2))
        y: Math.max(0, Math.min(wurzel.height - height, wurzel.fokusY - height / 2))
        width: 130
        height: 96
        radius: 8
        color: "transparent"
        border.width: 3
        border.color: kam.fokus == 2 ? "#5fd35f" : (kam.fokus == 3 ? "#ff5a4f" : "white")
        visible: kam.fokus > 0
        opacity: 0.85
    }

    // --- top: exposure and status ----------------------------------------
    Text {
        id: belichtungsText
        anchors { top: parent.top; topMargin: 8; horizontalCenter: parent.horizontalCenter }
        text: kam.belichtung
        color: "white"
        font.pixelSize: 20
        style: Text.Outline
        styleColor: "black"
    }

    Rectangle {
        id: meldungsBox
        anchors { top: belichtungsText.bottom; topMargin: 6; horizontalCenter: parent.horizontalCenter }
        width: meldungsText.paintedWidth + 32
        height: meldungsText.paintedHeight + 16
        radius: 8
        color: "#c0000000"
        visible: meldungsText.text != ""
        Text {
            id: meldungsText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, 520)
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: kam.meldung != "" ? kam.meldung : (hilfeTimer.running ? modusHilfe[kam.modus] : "")
            color: "white"
            font.pixelSize: 22
        }
    }

    Timer {
        id: hilfeTimer
        interval: 3500
    }

    // --- left: modes ----------------------------------------------------
    Column {
        anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
        spacing: 10
        Repeater {
            model: 4
            Rectangle {
                width: 104
                height: 76
                radius: 12
                color: kam.modus == index ? "#e6e8412f" : "#99000000"
                border.width: 2
                border.color: kam.modus == index ? "white" : "#80ffffff"
                Text {
                    anchors.centerIn: parent
                    horizontalAlignment: Text.AlignHCenter
                    text: modusNamen[index]
                    color: "white"
                    font.pixelSize: 21
                    font.bold: kam.modus == index
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: !kam.beschaeftigt
                    onClicked: { kam.modus = index; hilfeTimer.restart() }
                }
            }
        }
    }

    // --- right: last picture and shutter ---------------------------------
    Rectangle {
        id: vorschau
        anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 14 }
        width: 104
        height: 60
        radius: 6
        color: "#222"
        border.color: "#80ffffff"
        border.width: 2
        visible: kam.letztesBild != ""
        clip: true
        Image {
            anchors.fill: parent
            anchors.margins: 2
            source: kam.letztesBild != "" ? "file://" + kam.letztesBild : ""
            sourceSize.width: 208
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            smooth: true
        }
        MouseArea {
            anchors.fill: parent
            onClicked: Qt.openUrlExternally("file://" + kam.letztesBild)
        }
    }

    Rectangle {
        id: ausloeser
        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
        width: 108
        height: 108
        radius: 54
        color: "#60000000"
        border.width: 5
        border.color: kam.bereit ? "white" : "#80ffffff"
        Rectangle {
            anchors.centerIn: parent
            width: 80
            height: 80
            radius: 40
            color: ausloeserMaus.pressed ? "#b02a1d" : (kam.bereit ? "#e8412f" : "#60e8412f")
            visible: !kam.beschaeftigt
        }
        BusyIndicator {
            anchors.centerIn: parent
            platformStyle: BusyIndicatorStyle { size: "large"; inverted: true }
            running: kam.beschaeftigt
            visible: kam.beschaeftigt
        }
        MouseArea {
            id: ausloeserMaus
            anchors.fill: parent
            onClicked: {
                if (kam.fokus != 2) {
                    wurzel.fokusX = wurzel.width / 2
                    wurzel.fokusY = wurzel.height / 2
                }
                kam.ausloesen()
            }
        }
    }

    // --- bottom: settings of the current mode ----------------------------
    Row {
        id: leiste
        anchors { bottom: parent.bottom; bottomMargin: 12; horizontalCenter: parent.horizontalCenter }
        spacing: 10

        // exposure compensation (Auto, Sport, Nacht)
        Row {
            spacing: 6
            visible: kam.modus != 2
            Chip { text: "−"; breite: 56; onGeklickt: kam.ev = Math.max(-2, kam.ev - 0.5) }
            Chip {
                text: (kam.ev > 0 ? "+" : (kam.ev < 0 ? "−" : "±")) + Math.abs(kam.ev).toFixed(1) + " EV"
                breite: 104
                gewaehlt: kam.ev != 0
                onGeklickt: kam.ev = 0
            }
            Chip { text: "+"; breite: 56; onGeklickt: kam.ev = Math.min(2, kam.ev + 0.5) }
        }

        // exposure time (Sport Nacht)
        Row {
            spacing: 6
            visible: kam.modus == 2
            Repeater {
                model: [30, 60, 125]
                Chip {
                    text: "1/" + modelData
                    gewaehlt: kam.zeitNenner == modelData
                    onGeklickt: kam.zeitNenner = modelData
                }
            }
        }

        // frames per picture (Nacht)
        Row {
            spacing: 6
            visible: kam.modus == 3
            Repeater {
                model: [3, 5, 8]
                Chip {
                    text: modelData + "×"
                    breite: 64
                    gewaehlt: kam.bilderProFoto == modelData
                    onGeklickt: kam.bilderProFoto = modelData
                }
            }
        }

        Chip {
            visible: kam.modus == 3
            text: kam.ausDerHand ? "Hand" : "Aufgelegt"
            breite: 124
            gewaehlt: kam.ausDerHand
            onGeklickt: { kam.ausDerHand = !kam.ausDerHand; hilfeTimer.restart() }
        }

        Chip {
            text: kam.originaleBehalten ? "RAW: ja" : "RAW: nein"
            breite: 150
            gewaehlt: kam.originaleBehalten
            onGeklickt: kam.originaleBehalten = !kam.originaleBehalten
        }
    }
}
