import QtQuick 2.0

// a card that is a switch: all of it can be pressed
Card {
    id: me
    property string name: ""
    property string hint: ""
    property int now: 0
    signal picked(int value)
    height: 108
    Rectangle { anchors.fill: parent; radius: parent.radius; color: plane.overTonal; opacity: area.pressed ? 0.08 : 0; Behavior on opacity { NumberAnimation { duration: 140 } } }
    Column {
        anchors { left: parent.left; leftMargin: 24; right: knob.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: me.name; color: plane.ink; font.pixelSize: 27 }
        Text { objectName: me.objectName + "Hint"; visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: me.hint; color: plane.soft; font.pixelSize: 21 }
    }
    Rectangle {
        id: knob
        anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
        width: 88; height: 50; radius: 25; color: me.now ? plane.primary : plane.raised; border.color: plane.soft; border.width: me.now ? 0 : 2
        Rectangle {
            x: me.now ? parent.width - width - 6 : 10; anchors.verticalCenter: parent.verticalCenter
            width: me.now ? 38 : 28; height: width; radius: width / 2; color: me.now ? plane.overPrimary : plane.soft
            Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }
    }
    MouseArea { id: area; anchors.fill: parent; onClicked: me.picked(me.now ? 0 : 1) }
}
