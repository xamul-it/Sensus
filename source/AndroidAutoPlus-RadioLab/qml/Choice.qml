import QtQuick 2.0

// a line in a card of settings: its name, and the values side by side, the one that is used filled
Item {
    id: me
    property string name: ""
    property variant values: []
    property variant texts: []
    property int now: 0
    property int at: 0
    signal picked(int value)
    function look() { for (var i = 0; i < values.length; i++) if (values[i] === now) at = i; }
    onNowChanged: look()
    onValuesChanged: look()
    height: 80
    Text { x: 24; height: parent.height; verticalAlignment: Text.AlignVCenter; text: me.name; color: plane.ink; font.pixelSize: 27 }
    Rectangle {
        id: frame
        property real part: (width - 8) / Math.max(1, me.values.length)
        anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
        width: 480; height: 64; radius: 32; color: plane.back
        Rectangle { x: 4 + me.at * frame.part; y: 4; width: frame.part; height: 56; radius: 28; color: plane.chosen; Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } } }
        Repeater {
            model: me.values.length
            Item {
                x: 4 + index * frame.part; y: 4; width: frame.part; height: 56
                Rectangle { anchors.fill: parent; radius: 28; color: plane.overTonal; opacity: area.pressed ? 0.12 : 0 }
                Text { anchors.centerIn: parent; text: me.texts[index]; color: index === me.at ? plane.overChosen : plane.soft; font.pixelSize: 24 }
                MouseArea { id: area; anchors.fill: parent; anchors.topMargin: -12; anchors.bottomMargin: -12; onClicked: me.picked(me.values[index]) }
            }
        }
    }
}
