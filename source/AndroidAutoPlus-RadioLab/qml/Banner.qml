import QtQuick 2.0

// the strip above the small view, where the unit takes the touches: the next turn, else the song, else the app's name. All at the bottom of it, clear of what
// the unit draws on top (as in SPAppstore). While these pages show the turn and the song themselves, it is the name.
Item {
    id: me
    property int what: !plane.showing ? 0 : plane.guiding === 1 ? 1 : plane.songTitle !== "" ? 2 : 0
    property string first: what === 1 ? (plane.distance !== "" ? plane.distance : plane.turn) : what === 2 ? plane.songTitle : "Android Auto+"
    property string second: what === 1 ? (plane.distance !== "" ? plane.turn : "") : what === 2 ? plane.songArtist : plane.phone
    Item {
        id: picture
        x: 20; width: 96; height: 96; anchors { bottom: parent.bottom; bottomMargin: 14 }
        Rectangle { visible: me.what === 1; anchors.fill: parent; radius: 20; color: plane.chosen }
        Image { visible: me.what === 1; anchors.centerIn: parent; width: 80; height: 80; smooth: true; source: "icons/sign" + (plane.sign > 0 && plane.sign < 17 ? plane.sign : 1) + ".png" }
        Image { id: cover; objectName: "bannerCover"; visible: me.what === 2 && status === Image.Ready; anchors.fill: parent; smooth: true; cache: false; fillMode: Image.PreserveAspectFit
                sourceSize.width: 192; sourceSize.height: 192; source: plane.cover === "" ? "" : "file://" + plane.cover.replace(/\\/g, "/") }
        Image { visible: me.what !== 1 && !cover.visible; anchors.centerIn: parent; width: 140; height: 140; smooth: true; source: "icons/app.png" }
    }
    Column {
        anchors { left: picture.right; leftMargin: 18; right: parent.right; rightMargin: 20; verticalCenter: picture.verticalCenter }
        spacing: 2
        Text { objectName: "bannerFirst"; width: parent.width; elide: Text.ElideRight; text: me.first; textFormat: Text.PlainText; color: plane.ink; font.pixelSize: me.what === 1 ? 46 : 38; font.bold: true }
        Text { objectName: "bannerSecond"; width: parent.width; visible: text !== ""; elide: Text.ElideRight; text: me.second; textFormat: Text.PlainText; color: plane.soft; font.pixelSize: 26 }
    }
}
