import QtQuick 2.0

// a round button with a sign
Item {
    id: me
    property string sign: ""
    property bool strong: false
    signal hit()
    width: 84; height: 84
    Rectangle { anchors.fill: parent; radius: width / 2; color: plane.tonal; visible: me.strong }
    Rectangle { anchors.fill: parent; radius: width / 2; color: plane.overTonal; opacity: area.pressed ? 0.18 : 0; Behavior on opacity { NumberAnimation { duration: 140 } } }
    Image { anchors.centerIn: parent; width: 52; height: 52; smooth: true; source: "icons/" + me.sign + ".png" }
    MouseArea { id: area; anchors.fill: parent; onClicked: me.hit() }
}
