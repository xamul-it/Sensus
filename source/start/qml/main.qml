// SPDX-License-Identifier: MIT
// Start. The unit has Qt 5.1: QtQuick 2.0 and ES5 JavaScript only, no QtQuick.Controls.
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
    signal launchRequested()
    signal copyLogsRequested()
    property int launchState: 0
    property string stickStatus: ""

    Rectangle {
        objectName: "banner"
        x: root.placeX; y: root.placeY - root.banner
        width: root.placeWidth; height: root.banner
        visible: root.banner > 0
        color: "#181818"
        Image { id: logo; x: 28; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; source: "logo.png" }
        Text {
            anchors.left: logo.right; anchors.leftMargin: 20; anchors.verticalCenter: logo.verticalCenter
            text: "Start"; color: "#ffffff"; font.pixelSize: 44
        }
    }

    Rectangle {
        x: root.placeX; y: root.placeY
        width: root.placeWidth; height: root.placeHeight
        color: "#181818"
        clip: true

        Column {
            anchors.centerIn: parent; width: parent.width - 64; spacing: 24
            Text { width: parent.width; text: "ANDROID AUTO+ RADIO LAB"; color: "#edf5fa"; font.pixelSize: 34; horizontalAlignment: Text.AlignHCenter }
            Text {
                objectName: "status"
                width: parent.width
                text: root.launchState === 1 ? "Richiesta di avvio inviata. Attendere."
                    : root.launchState === 2 ? "Radio Lab non risulta installato o QtArbiter non ha accettato la richiesta."
                    : root.launchState === 3 ? "Radio Lab ha accettato la richiesta di avvio."
                    : "Tocca il pulsante per aprire Radio Lab."
                color: "#b3c5ce"; font.pixelSize: 23; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter
            }
            // while the request is with QtArbiter the button is dimmed and takes no touch
            Button { objectName: "launch"; live: root.launchState !== 1; width: parent.width; height: 110; label: "Avvia Radio Lab"; base: "#176451"; onTapped: root.launchRequested() }
            Button { objectName: "copyLogs"; width: parent.width; height: 90; label: "Copy logs to USB"; onTapped: root.copyLogsRequested() }
            Text { objectName: "stickStatus"; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; font.pixelSize: 22; color: "#b3c5ce"; text: root.stickStatus }
        }
    }
}
