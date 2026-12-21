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

    property variant modusNamen: ["Auto", "Sport", "Sport\nNacht", "Nacht", "Tag", "HDR"]
    // order of the mode buttons (values of Kamera.modus)
    property variant modusReihe: [4, 5, 0, 1, 2, 3]
    property bool zeitWaehlbar: kam.modus == 0 || kam.modus == 3 || kam.modus == 4
    property variant zeiten: [0, 1000, 2000, 4000, 8000, 16667, 33333, 66667, 125000, 250000, 500000, 1000000]
    function zeitName(us) {
        if (us <= 0) return "Auto"
        if (us >= 450000) return (us / 1e6).toFixed(1).replace(".", ",") + " s"
        return "1/" + Math.round(1e6 / us)
    }
    property variant modusHilfe: [
        "Automatik",
        "Kurze Belichtung für Bewegtes, z. B. aus dem Zug",
        "1/" + kam.zeitNenner + " s, danach aufgehellt und entrauscht",
        kam.bilderProFoto + " Bilder werden übereinandergelegt. "
            + (kam.ausDerHand ? "Aus der Hand: kurze Einzelbilder, möglichst ruhig halten."
                              : "Handy ruhig auflegen."),
        "Tageslicht: geringste Verstärkung, volle Auflösung, Rauschfilter nur bei Bedarf",
        "3 Belichtungen (−2, 0, +2) zu einem Bild: heller Himmel und dunkle Schatten zugleich. Ruhig halten."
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
            text: kam.meldung != "" ? kam.meldung
                  : (lookTimer.running ? lookHilfe : (hilfeTimer.running ? modusHilfe[kam.modus] : ""))
            color: "white"
            font.pixelSize: 22
        }
    }

    Timer {
        id: hilfeTimer
        interval: 3500
    }
    Timer {
        id: lookTimer
        interval: 3500
        onTriggered: hilfeTimer.stop()
    }
    property string lookHilfe: kam.nachtNatuerlich
        ? "Dunkle Bilder natürlich: wie gesehen, Lichter behalten ihre Farbe"
        : "Dunkle Bilder hell: möglichst viel sichtbar, Farben neutral"

    // --- left: modes ----------------------------------------------------
    Column {
        anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
        spacing: 8
        Repeater {
            model: modusReihe
            Rectangle {
                property int modus: modelData
                width: 104
                height: 62
                radius: 12
                color: kam.modus == modus ? "#e6e8412f" : "#99000000"
                border.width: 2
                border.color: kam.modus == modus ? "white" : "#80ffffff"
                Text {
                    anchors.centerIn: parent
                    horizontalAlignment: Text.AlignHCenter
                    text: modusNamen[modus]
                    color: "white"
                    font.pixelSize: 21
                    font.bold: kam.modus == modus
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: !kam.beschaeftigt
                    onClicked: { kam.modus = modus; hilfeTimer.restart() }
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

    // manual exposure time (Tag, Auto, Nacht), under the shutter
    Chip {
        anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 12 }
        visible: zeitWaehlbar
        breite: 104
        text: zeitName(kam.zeitManuell)
        gewaehlt: kam.zeitManuell > 0
        onGeklickt: if (!kam.beschaeftigt) zeitWahl.open()
    }
    Text {
        anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 66 }
        width: 104
        horizontalAlignment: Text.AlignHCenter
        visible: zeitWaehlbar
        text: "Zeit"
        color: "white"; font.pixelSize: 18
        style: Text.Outline; styleColor: "black"
    }
    ListModel { id: zeitListe }
    SelectionDialog {
        id: zeitWahl
        titleText: "Belichtungszeit"
        model: zeitListe
        Component.onCompleted: {
            for (var i = 0; i < zeiten.length; i++)
                zeitListe.append({ name: i == 0 ? "Automatisch" : zeitName(zeiten[i]) + (zeiten[i] < 450000 ? " s" : "") })
        }
        onStatusChanged: if (status == DialogStatus.Opening) {
            var w = 0
            for (var i = 0; i < zeiten.length; i++)
                if (zeiten[i] == kam.zeitManuell) w = i
            selectedIndex = w
        }
        onAccepted: kam.zeitManuell = zeiten[selectedIndex]
    }

    // --- bottom: settings of the current mode ----------------------------
    Row {
        id: leiste
        anchors { bottom: parent.bottom; bottomMargin: 12; left: parent.left; leftMargin: 126 }
        spacing: 8

        // exposure compensation (Auto, Sport, Nacht)
        Row {
            spacing: 6
            visible: kam.modus != 2
            Chip { text: "−"; breite: 52; onGeklickt: kam.ev = Math.max(-2, kam.ev - 0.5) }
            Chip {
                text: (kam.ev > 0 ? "+" : (kam.ev < 0 ? "−" : "±")) + Math.abs(kam.ev).toFixed(1) + " EV"
                breite: 96
                gewaehlt: kam.ev != 0
                onGeklickt: kam.ev = 0
            }
            Chip { text: "+"; breite: 52; onGeklickt: kam.ev = Math.min(2, kam.ev + 0.5) }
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
                    breite: 52
                    gewaehlt: kam.bilderProFoto == modelData
                    onGeklickt: kam.bilderProFoto = modelData
                }
            }
        }

        Chip {
            visible: kam.modus == 3
            text: kam.ausDerHand ? "Hand" : "Aufgelegt"
            breite: 108
            gewaehlt: kam.ausDerHand
            onGeklickt: { kam.ausDerHand = !kam.ausDerHand; hilfeTimer.restart() }
        }

        Chip {
            id: rawChip
            text: "RAW"
            breite: 72
            gewaehlt: kam.originaleBehalten
            onGeklickt: kam.originaleBehalten = !kam.originaleBehalten
        }
    }

    // night look of dark pictures (Nacht, Sport Nacht, Auto when too dark),
    // above the bar: the Nacht row is full
    Chip {
        anchors { bottom: leiste.top; bottomMargin: 8; right: leiste.right }
        visible: kam.modus == 0 || kam.modus == 2 || kam.modus == 3
        breite: 128
        text: kam.nachtNatuerlich ? "Natürlich" : "Hell"
        gewaehlt: !kam.nachtNatuerlich
        onGeklickt: { kam.nachtNatuerlich = !kam.nachtNatuerlich; lookTimer.restart() }
    }
}
