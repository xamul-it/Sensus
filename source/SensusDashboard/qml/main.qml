// SPDX-License-Identifier: MIT
import QtQuick 2.0
Item {
    id: root
    width: 768; height: 1024
    property int placeX: 0; property int placeY: 0
    property int placeWidth: 0; property int placeHeight: 0
    property int banner: 0; property int full: 0
    property int status: 0; property int samples: 0; property int extensionAvailable: 0
    property string carData: "—"; property string extensionData: "—"
    property string gearCandidate: "—"; property string speedCandidate: "—"
    property bool learning: false
    // Learn state, sent by host/learn.c. Binary states: -1 not mapped, 0 first state, 1 second state.
    property int learnSensor: 0; property int learnStep: 0; property int learnRecords: 0
    property int learnDamaged: 0; property int learnMessage: 0; property int learnExportStatus: 0
    property int candidateCount: 0; property int candidateIndex: 0; property int candidateBit: -1
    property int liveState: -1
    property int state0: -1; property int state1: -1; property int state2: -1; property int state3: -1
    property int state4: -1; property int state5: -1; property int state6: -1; property int state7: -1
    property int fuelLevel: -1
    property string learnExportPath: ""
    property variant sensorNames: ["Driver door", "Passenger door", "Rear left door", "Rear right door", "Driver window", "Passenger window", "Engine", "Ready to drive", "Fuel level"]
    property variant closedWords: ["CLOSED", "CLOSED", "CLOSED", "CLOSED", "CLOSED", "CLOSED", "OFF", "NOT READY"]
    property variant openWords: ["OPEN", "OPEN", "OPEN", "OPEN", "OPEN", "OPEN", "RUNNING", "READY"]
    property variant firstActions: ["close the driver door", "close the passenger door", "close the rear left door", "close the rear right door", "close the driver window", "close the passenger window", "switch the engine off", "put the car in the not-ready state"]
    property variant secondActions: ["open the driver door", "open the passenger door", "open the rear left door", "open the rear right door", "open the driver window", "open the passenger window", "start the engine", "put the car in the ready-to-drive state"]

    signal wantsFullScreen()
    signal connectRequested()
    signal learnSelect(int sensor)
    signal learnRecordState(int state)
    signal learnRecordLevel(int level)
    signal learnCandidate(int index)
    signal learnConfirm()
    signal learnReset()
    signal learnExport()

    function stateOf(i) {
        if (status !== 1) return -2;
        return [state0, state1, state2, state3, state4, state5, state6, state7][i];
    }
    function stateText(i) {
        var v = stateOf(i);
        if (v === -2) return "No data";
        if (v < 0) return "To map";
        return v === 1 ? openWords[i] : closedWords[i];
    }
    function stateColor(i) {
        var v = stateOf(i);
        return v === 1 ? "#f1c979" : v === 0 ? "#92d8c1" : "#7d909a";
    }
    function closedWord(i) { return i < 8 ? closedWords[i] : ""; }
    function openWord(i) { return i < 8 ? openWords[i] : ""; }
    function liveText() {
        if (learnSensor > 7) return "—";
        if (status !== 1) return "Connect first";
        if (liveState < 0) return "To map";
        return liveState === 1 ? openWords[learnSensor] : closedWords[learnSensor];
    }
    function liveColor() { return liveState === 1 ? "#f1c979" : liveState === 0 ? "#92d8c1" : "#7d909a"; }
    function canRecord() { return status === 1 && !learnDamaged && learnExportStatus !== 1; }
    function selectSensor(i) {
        fuelLevel = -1;
        learnSelect(i);
    }
    function learnInstruction() {
        var s = learnSensor;
        if (s > 7) return "Fuel is recorded as data only, with no mapping. Set the level shown on the dashboard with + and −, or leave it unknown, then record it.";
        if (learnStep === 0) return "Step 1 of 2: " + firstActions[s] + ". Keep it still, then record.";
        if (learnStep === 1) return "Step 2 of 2: " + secondActions[s] + ". Keep it still, then record.";
        if (learnStep === 2) return "Test it: " + secondActions[s] + ". The status must read " + openWords[s] + ". Then " + firstActions[s] + ": it must read " + closedWords[s] + ". If both match, confirm.";
        if (learnStep === 3) return "No bit changed between the two recordings. Record both states again, or reset this signal.";
        return "Mapped. The status on the main screen follows this signal.";
    }
    function messageText() {
        if (learnDamaged) return "Archive unavailable or incomplete: nothing is added. Keep the file for diagnosis.";
        switch (learnMessage) {
        case 1: return "First state recorded.";
        case 2: return "Second state recorded. Test the candidate below.";
        case 3: return "Confirmed. The status now follows this signal.";
        case 4: return "Mapping reset. Record the two states again.";
        case 5: return "Level recorded.";
        case -1: return "Press Read signals first.";
        case -2: return "Archive unavailable or incomplete: nothing is added.";
        case -3: return "Invalid level.";
        case -4: return "Already mapped: reset this signal to record it again.";
        case -5: return "No candidate selected.";
        }
        return "";
    }
    function exportText() {
        if (learnExportStatus === 1) return "Exporting…";
        if (learnExportStatus === 2) return "Saved to USB: " + learnExportPath;
        if (learnExportStatus === -1) return "No USB drive found.";
        if (learnExportStatus === -2) return "Export failed; local data kept.";
        return "The file contains raw signal bytes. Review it before publishing.";
    }

    Rectangle {
        x: root.placeX; y: root.placeY - root.banner; width: root.placeWidth; height: root.banner
        visible: root.banner > 0; color: "#101a23"
        Text { anchors { left: parent.left; leftMargin: 24; bottom: parent.bottom; bottomMargin: 14 }
            text: "SENSUS  /  DASHBOARD"; color: "#edf5fa"; font.pixelSize: 32 }
    }
    Rectangle {
        x: root.placeX; y: root.placeY; width: root.placeWidth; height: root.placeHeight
        color: "#101a23"; clip: true
        Flickable {
            visible: !root.learning
            anchors.fill: parent; contentWidth: width; contentHeight: panel.height + 40; clip: true
            Column {
                id: panel; x: 20; y: 12; width: parent.width - 40; spacing: 15
                Text { text: "Sensus Dashboard"; color: "#f1f7fa"; font.pixelSize: 40 }
                Text { width: parent.width; wrapMode: Text.WordWrap; font.pixelSize: 22; color: "#b3c5ce"
                    text: "Experimental reading • no simulated data\nThe signals are not decoded until you map them." }
                Rectangle {
                    width: parent.width; height: 86; radius: 12; color: "#1c303c"
                    Text {
                        anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                        color: "#e5f1f5"; font.pixelSize: 22
                        text: root.status === 0 ? "Not connected" : root.status === 1 ? "Interface available • readings " + root.samples : root.status === 2 ? "Unit not recognised as 3.2" : "Interface not available" }
                }
                Button { objectName: "connect"; width: parent.width; height: 70; label: "Read signals"; base: "#176451"; live: root.status !== 1; onTapped: root.connectRequested() }
                Row {
                    width: parent.width; spacing: 12
                    Rectangle {
                        width: parent.width - 212; height: 420; radius: 12; color: "#192a35"
                        Column {
                            anchors { fill: parent; margins: 16 }
                            spacing: 2
                            Text { text: "Vehicle status"; color: "#92d8c1"; font.pixelSize: 23 }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Driver door"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state0"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(0); color: root.stateColor(0); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Passenger door"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state1"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(1); color: root.stateColor(1); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Rear left door"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state2"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(2); color: root.stateColor(2); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Rear right door"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state3"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(3); color: root.stateColor(3); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Driver window"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state4"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(4); color: root.stateColor(4); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Passenger window"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state5"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(5); color: root.stateColor(5); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Engine"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state6"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(6); color: root.stateColor(6); font.pixelSize: 21 }
                            }
                            Item {
                                width: parent.width; height: 40
                                Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                    text: "Ready to drive"; color: "#e5f1f5"; font.pixelSize: 21 }
                                Text { objectName: "state7"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    text: root.stateText(7); color: root.stateColor(7); font.pixelSize: 21 }
                            }
                            Text { width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 17
                                text: "To map: not mapped yet. Open Learn to map it." }
                        }
                    }
                    Column {
                        width: 200; spacing: 8
                        Button { objectName: "openLearn"; width: parent.width; height: 120; label: "Learn"; base: "#176451"; onTapped: root.learning = true }
                        Text { width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 18
                            text: "Map a signal: record two states, then check it by hand." }
                    }
                }
                Rectangle {
                    width: parent.width; height: 165; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 8
                        Text { text: "Candidate fields • to verify"; color: "#f1c979"; font.pixelSize: 23 }
                        Text { objectName: "speedCandidateText"; text: "Speed (hypothesis): " + root.speedCandidate + " km/h"; color: "#f1f7fa"; font.pixelSize: 22 }
                        Text { objectName: "gearCandidateText"; text: "Gear (hypothesis), code: " + root.gearCandidate; color: "#f1f7fa"; font.pixelSize: 22 }
                        Text { text: "Values and units are not confirmed on the car"; color: "#b3c5ce"; font.pixelSize: 18 }
                    }
                }
                Rectangle {
                    width: parent.width; height: 260; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 8
                        Text { text: "CarSignal raw • 40 bytes"; color: "#92d8c1"; font.pixelSize: 23 }
                        Text { objectName: "carData"; text: root.carData; color: "#f1f7fa"; font.family: "monospace"; font.pixelSize: 21; textFormat: Text.PlainText }
                    }
                }
                Rectangle {
                    width: parent.width; height: 155; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 8
                        Text { text: "Extension raw • 14 bytes"; color: "#92d8c1"; font.pixelSize: 23 }
                        Text { text: root.status === 1 && !root.extensionAvailable ? "Not available" : root.extensionData; color: "#f1f7fa"; font.family: "monospace"; font.pixelSize: 21; textFormat: Text.PlainText }
                    }
                }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 20
                    text: "Position, battery, range and other signals are not decoded yet. A value being read does not prove it is valid." }
                Button { width: parent.width; height: 65; visible: !root.full; label: "Full screen"; onTapped: root.wantsFullScreen() }
            }
        }
        Flickable {
            objectName: "learnScroll"; visible: root.learning; anchors.fill: parent; contentWidth: width; contentHeight: learnPanel.height + 35; clip: true
            Column {
                id: learnPanel; x: 20; y: 12; width: parent.width - 40; spacing: 12
                Text { text: "Learn a signal"; color: "#f1f7fa"; font.pixelSize: 30 }
                Row {
                    width: parent.width; spacing: 8
                    Button { objectName: "previousSensor"; width: 75; height: 65; label: "‹"; onTapped: root.selectSensor((root.learnSensor + 8) % 9) }
                    Rectangle { width: parent.width - 166; height: 65; radius: 10; color: "#1c303c"
                        Text { anchors.centerIn: parent; text: root.sensorNames[root.learnSensor]; color: "#f1f7fa"; font.pixelSize: 22 } }
                    Button { objectName: "nextSensor"; width: 75; height: 65; label: "›"; onTapped: root.selectSensor((root.learnSensor + 1) % 9) }
                }
                Rectangle { visible: root.learnSensor < 8; width: parent.width; height: 100; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 14 }
                        spacing: 4
                        Text { text: "Status now"; color: "#92d8c1"; font.pixelSize: 20 }
                        Text { objectName: "liveText"; text: root.liveText(); color: root.liveColor(); font.pixelSize: 34 }
                    }
                }
                Text { objectName: "learnInstruction"; width: parent.width; wrapMode: Text.WordWrap; color: "#f1f7fa"; font.pixelSize: 24; text: root.learnInstruction() }
                Button { objectName: "recordFirst"; visible: root.learnSensor < 8 && (root.learnStep === 0 || root.learnStep === 3); width: parent.width; height: 70
                    label: "Record " + root.closedWord(root.learnSensor); base: "#176451"; live: root.canRecord(); onTapped: root.learnRecordState(0) }
                Button { objectName: "recordSecond"; visible: root.learnSensor < 8 && (root.learnStep === 1 || root.learnStep === 3); width: parent.width; height: 70
                    label: "Record " + root.openWord(root.learnSensor); base: "#176451"; live: root.canRecord(); onTapped: root.learnRecordState(1) }
                Rectangle { visible: root.learnSensor < 8 && root.learnStep === 2; width: parent.width; height: 120; radius: 12; color: "#1c303c"
                    Text { anchors { fill: parent; margins: 14 } wrapMode: Text.WordWrap; color: "#f1f7fa"; font.pixelSize: 21
                        text: "Candidate " + (root.candidateIndex + 1) + " of " + root.candidateCount + ". Compare the status above with the car: if it matches, confirm. Otherwise go to the next candidate." } }
                Row {
                    visible: root.learnSensor < 8 && root.learnStep === 2 && root.candidateCount > 1; width: parent.width; spacing: 8
                    Button { objectName: "candidatePrev"; width: 90; height: 60; label: "‹"; onTapped: root.learnCandidate((root.candidateIndex + root.candidateCount - 1) % root.candidateCount) }
                    Text { width: parent.width - 196; height: 60; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter; color: "#b3c5ce"; font.pixelSize: 18
                        text: "Bit " + Math.floor(root.candidateBit / 8) + ":" + (root.candidateBit % 8) }
                    Button { objectName: "candidateNext"; width: 90; height: 60; label: "›"; onTapped: root.learnCandidate((root.candidateIndex + 1) % root.candidateCount) }
                }
                Button { objectName: "confirmCandidate"; visible: root.learnSensor < 8 && root.learnStep === 2; width: parent.width; height: 70
                    label: "Confirm: the status follows the car"; base: "#176451"; live: root.canRecord(); onTapped: root.learnConfirm() }
                Text { visible: root.learnSensor < 8 && root.learnStep === 4; width: parent.width; wrapMode: Text.WordWrap; color: "#f1c979"; font.pixelSize: 22
                    text: "Mapped to byte " + Math.floor(root.candidateBit / 8) + ", bit " + (root.candidateBit % 8) + ". Verified by you on the car." }
                Button { objectName: "resetSignal"; visible: root.learnSensor < 8 && root.learnStep >= 2 && root.learnStep <= 4; width: parent.width; height: 60
                    label: "Reset this signal"; live: !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnReset() }
                Row {
                    visible: root.learnSensor === 8; width: parent.width; spacing: 8
                    Button { objectName: "fuelMinus"; width: 70; height: 60; label: "−"; onTapped: root.fuelLevel = Math.max(0, root.fuelLevel - 5) }
                    Text { width: parent.width - 250; height: 60; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter; color: "#f1f7fa"; font.pixelSize: 22
                        text: root.fuelLevel < 0 ? "Level unknown" : root.fuelLevel + "% shown" }
                    Button { objectName: "fuelPlus"; width: 70; height: 60; label: "+"; onTapped: root.fuelLevel = root.fuelLevel < 0 ? 0 : Math.min(100, root.fuelLevel + 5) }
                    Button { objectName: "fuelUnknown"; width: 80; height: 60; pixels: 19; label: "Unknown"; onTapped: root.fuelLevel = -1 }
                }
                Button { objectName: "recordLevel"; visible: root.learnSensor === 8; width: parent.width; height: 70; label: "Record level"; base: "#176451"; live: root.canRecord(); onTapped: root.learnRecordLevel(root.fuelLevel) }
                Text { objectName: "learnFeedback"; width: parent.width; wrapMode: Text.WordWrap; color: root.learnMessage < 0 || root.learnDamaged ? "#ffb4a9" : "#b3c5ce"; font.pixelSize: 21
                    text: root.messageText() }
                Button { objectName: "exportLearn"; width: parent.width; height: 70; label: "Export to USB"; live: root.learnRecords > 0 && !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnExport() }
                Text { objectName: "exportStatus"; width: parent.width; wrapMode: Text.WrapAnywhere; color: root.learnExportStatus < 0 ? "#ffb4a9" : "#b3c5ce"; font.pixelSize: 20
                    text: root.exportText() }
                Button { objectName: "backDashboard"; width: parent.width; height: 65; label: "Back to dashboard"; onTapped: root.learning = false }
            }
        }
    }
}
