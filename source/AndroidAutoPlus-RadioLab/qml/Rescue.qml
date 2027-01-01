// shown when main.qml cannot be loaded on this unit (src/main.cpp), so that there is never just a black tile.
// It uses no other file and only the plainest items.
import QtQuick 2.0

Item {
    id: plane
    width: 768; height: 1024
    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int freeY: 0
    property int layoutState: 0
    property int identity: 0
    property string head: ""
    property string detail: ""
    signal fullScreenAsked()
    signal command(int what, int value)
    signal finger(int kind, int id, int x, int y)
    Rectangle {
        x: plane.safeX; y: plane.safeY; color: "#131314"
        width: plane.safeWidth > 0 ? plane.safeWidth : plane.width
        height: plane.safeHeight > 0 ? plane.safeHeight : plane.height
    }
    Column {
        x: plane.safeX + 40; y: Math.max(plane.safeY, plane.freeY) + 40; spacing: 24
        width: (plane.safeWidth > 0 ? plane.safeWidth : plane.width) - 80
        Text { text: "Android Auto+: this page does not work"; color: "#e3e3e3"; font.pixelSize: 36 }
        Text { width: parent.width; wrapMode: Text.WordWrap; color: "#c4c7c5"; font.pixelSize: 26; textFormat: Text.PlainText
               text: "Something in it does not fit this unit. What went wrong is in view.log in the folder homebrew/logs/AAProdigy." }
        Text { width: parent.width; wrapMode: Text.WordWrap; color: "#a8c7fa"; font.pixelSize: 26; textFormat: Text.PlainText; text: plane.head + "\n" + plane.detail }
    }
}
