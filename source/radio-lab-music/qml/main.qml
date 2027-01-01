// SPDX-License-Identifier: MIT
// Radio Lab Music. The unit has Qt 5.1: QtQuick 2.0 and ES5 JavaScript only, no QtQuick.Controls.
// The window covers the whole screen and is see-through; the kit's host/tile.cpp says which part of it is ours.
import QtQuick 2.0

Item {
    id: root
    width: 768
    height: 1024

    // set by the host
    property int placeX: 0
    property int placeY: 0
    property int placeWidth: 0
    property int placeHeight: 0
    property int banner: 0                  // the height above the place where the unit takes the touches: room for a title
    property int full: 0
    signal wantsFullScreen()

    // The app's own. What the page tells the program is a signal named in host/page.def; what the program tells the page is a property.
    signal buttonRequested(int code)
    signal copyLogsRequested()
    // 0: waiting for Radio Lab, 1: playing, 2: the car's output is not there
    property int musicState: 0
    property string stickStatus: ""

    Rectangle {
        x: root.placeX; y: root.placeY - root.banner
        width: root.placeWidth; height: root.banner
        visible: root.banner > 0
        color: "#181818"
        Text {
            anchors.left: parent.left; anchors.leftMargin: 28; anchors.verticalCenter: parent.verticalCenter
            text: "Radio Lab Music"; color: "#ffffff"; font.pixelSize: 44
        }
    }

    Rectangle {
        x: root.placeX; y: root.placeY
        width: root.placeWidth; height: root.placeHeight
        color: "#181818"
        clip: true

        Column {
            anchors.centerIn: parent; width: parent.width - 64; spacing: 28
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap; font.pixelSize: 26; color: "#b3c5ce"
                text: root.musicState === 1 ? "Musica del telefono"
                    : root.musicState === 2 ? "L'uscita audio dell'auto non è disponibile"
                    : "In attesa di Radio Lab"
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter; spacing: 24
                Button { objectName: "previous"; width: 180; height: 110; label: "Indietro"; pixels: 26; onTapped: root.buttonRequested(88) }
                Button { objectName: "playPause"; width: 180; height: 110; label: "Play/Pausa"; pixels: 26; base: "#176451"; onTapped: root.buttonRequested(85) }
                Button { objectName: "next"; width: 180; height: 110; label: "Avanti"; pixels: 26; onTapped: root.buttonRequested(87) }
            }
            Button { objectName: "copyLogs"; width: 420; height: 90; label: "Copy logs to USB"; pixels: 26; onTapped: root.copyLogsRequested() }
            Text { objectName: "stickStatus"; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; font.pixelSize: 22; color: "#b3c5ce"; text: root.stickStatus }
        }
    }
}
