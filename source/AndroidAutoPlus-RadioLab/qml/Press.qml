import QtQuick 2.0

// a button with a text: filled when it is the main thing to do, else tonal
Rectangle {
    id: me
    property string label: ""
    property bool strong: false
    signal hit()
    height: 76; radius: height / 2
    color: strong ? plane.primary : plane.tonal
    Rectangle { anchors.fill: parent; radius: parent.radius; color: words.color; opacity: area.pressed ? 0.18 : 0; Behavior on opacity { NumberAnimation { duration: 140 } } }
    Text { id: words; anchors.centerIn: parent; text: me.label; textFormat: Text.PlainText; color: me.strong ? plane.overPrimary : plane.overTonal; font.pixelSize: 26 }
    MouseArea { id: area; anchors.fill: parent; onClicked: me.hit() }
}
