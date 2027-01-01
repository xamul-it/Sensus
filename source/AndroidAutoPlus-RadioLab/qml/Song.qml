import QtQuick 2.0

// what is playing, with its buttons
Item {
    id: me
    Column {
        anchors { left: parent.left; right: keys.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        spacing: 4
        Text { width: parent.width; elide: Text.ElideRight; text: plane.songTitle; textFormat: Text.PlainText; color: plane.ink; font.pixelSize: 32 }
        Text { width: parent.width; visible: text !== ""; elide: Text.ElideRight; text: plane.songArtist; textFormat: Text.PlainText; color: plane.soft; font.pixelSize: 24 }
    }
    Row {
        id: keys
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        Knob { sign: "previous"; onHit: plane.command(10, 88) }
        Knob { sign: plane.playing ? "pause" : "play"; strong: true; onHit: plane.command(10, 85) }
        Knob { sign: "next"; onHit: plane.command(10, 87) }
    }
}
