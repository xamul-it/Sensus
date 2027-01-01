import QtQuick 2.0

// The app's pages in a window on the PC, with what the car's program does played by a few lines: python tests/try.py
Rectangle {
    id: desk
    property real zoom: 1
    property int unit: 32
    property int phone: 0
    property string said: ""
    width: 1088 * zoom; height: 896 * zoom; color: "#304050"
    function p() { return page.item; }
    function tell(s) { said = (s + "\n" + said).split("\n").slice(0, 7).join("\n"); }
    function state() {
        var a = p(); a.oldUnit = unit === 30 ? 1 : 0;
        a.connected = phone; a.stage = phone ? 6 : 0; a.phone = phone ? "A phone" : "";
        a.head = phone ? "Android Auto" : "Connect your phone"; a.detail = phone ? "" : "Plug it in and unlock it.";
    }
    function fresh() { var a = p(); a.night0 = 0; a.size = 100; a.dpi = 0; a.resolution = 720; a.fps = 30; a.mic = 1; a.wireless = 1; a.fullScreen = 1; a.display = 2; a.mapHeld = 0; a.map = unit === 30 ? 0 : 3; a.asking = 0; tell("as delivered on this unit"); }
    function done(what, v) {
        var a = p(), names = { 1: "connect again", 2: "back to Android Auto", 3: "resolution", 4: "fps", 5: "size", 6: "theme", 7: "microphone", 8: "Wi-Fi", 12: "maps", 13: "pages", 14: "full screen at start", 15: "dpi" };
        tell((names[what] || "command " + what) + ": " + v);
        if (what === 1 && phone) { phone = 0; state(); again.restart(); }
        if (what === 3) a.resolution = v;
        if (what === 4) a.fps = v;
        if (what === 5) { a.size = v; a.dpi = 0; }
        if (what === 6) a.night0 = v;
        if (what === 7) a.mic = v;
        if (what === 8) a.wireless = v;
        if (what === 12) { a.map = v; if (v === 3) { a.display = 2; a.mapHeld = 0; } }
        if (what === 14) a.fullScreen = v;
        if (what === 15) a.dpi = v;
    }
    Timer { id: again; interval: 2500; onTriggered: { desk.phone = 1; desk.state(); } }
    Item {
        scale: desk.zoom; transformOrigin: Item.TopLeft; width: 1088; height: 896
        Item {
            x: 20; y: 20; width: 748; height: 856; clip: true
            Loader { id: page; width: 748; height: 856; source: "../qml/main.qml"
                onLoaded: {
                    var a = item; a.safeWidth = 748; a.safeHeight = 856; a.viewWidth = 748; a.viewHeight = 856; a.layoutState = 4; a.identity = 1; a.version = "local test"; a.leaf = 1;
                    a.command.connect(desk.done); desk.state(); desk.fresh();
                }
            }
        }
        Column {
            x: 792; y: 20; width: 276; spacing: 12
            Text { text: "Pretend"; color: "white"; font.pixelSize: 24 }
            Repeater {
                model: ["IHU 3.1 / 3.2", "IHU 3.0", "Phone connected", "Map stopped", "Microphone off", "Cable only", "Start over"]
                Rectangle {
                    width: 276; height: 52; radius: 8
                    property bool on: index === 0 ? desk.unit === 32 : index === 1 ? desk.unit === 30 : index === 2 ? desk.phone === 1 : !page.item ? false : index === 3 ? page.item.mapHeld === 1 : index === 4 ? page.item.mic === 0 : index === 5 ? page.item.wireless === 0 : false
                    color: on ? "#e0e8f0" : "#203040"
                    Text { anchors.centerIn: parent; text: modelData; color: parent.on ? "#102030" : "white"; font.pixelSize: 20 }
                    MouseArea { anchors.fill: parent; onClicked: {
                        var a = page.item;
                        if (index < 2) { desk.unit = index ? 30 : 32; desk.state(); desk.fresh(); }
                        if (index === 2) { again.stop(); desk.phone = desk.phone ? 0 : 1; desk.state(); }
                        if (index === 3) a.mapHeld = a.mapHeld ? 0 : 1;
                        if (index === 4) a.mic = a.mic ? 0 : 1;
                        if (index === 5) a.wireless = a.wireless ? 0 : 1;
                        if (index === 6) desk.fresh();
                    } }
                }
            }
            Text { text: "What the app is told"; color: "white"; font.pixelSize: 24 }
            Text { width: 276; text: desk.said; color: "#c0d0e0"; font.pixelSize: 18; wrapMode: Text.WordWrap }
        }
    }
}
