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
    property int learnSensor: 0; property int learnPhase: 0; property int learnRecords: 0
    property int learnDamaged: 0; property int learnMessage: 0; property int learnExportStatus: 0
    property int fuelLevel: -1
    property int candidateCount: 0; property int candidateIndex: 0; property int candidateBit: -1; property int confirmedBit: -1; property int rejectedBit: -1
    property string learnSummary: ""; property string learnExportPath: ""
    property variant sensorNames: ["Porta guidatore", "Porta passeggero", "Porta posteriore sinistra", "Porta posteriore destra", "Finestrino guidatore", "Finestrino passeggero", "Motore termico", "Vettura pronta", "Carburante"]
    function learnInstruction() {
        if (learnSensor === 8) return "Segna il livello indicato dal quadro, se noto. Rilevazione " + (learnPhase + 1) + " di 3: anche in giorni diversi, per esempio prima e dopo il rifornimento.";
        if (learnSensor === 6) return learnPhase === 1 ? "Con vettura ferma: motore termico acceso. Attendi che lo stato si stabilizzi." : "Con vettura ferma: motore termico spento. Attendi che lo stato si stabilizzi.";
        if (learnSensor === 7) return learnPhase === 1 ? "Con vettura ferma: metti la vettura nello stato pronta alla marcia." : "Con vettura ferma: vettura non pronta alla marcia.";
        var thing = learnSensor < 4 ? "la porta indicata" : "il finestrino indicato";
        return (learnPhase === 1 ? "Apri " : "Chiudi ") + thing + " e attendi che sia fermo.";
    }
    signal wantsFullScreen()
    signal connectRequested()
    signal learnSelect(int sensor)
    signal learnCapture(int level)
    signal learnExport()
    signal learnCandidate(int index)
    signal learnConfirm()
    signal learnAbort()
    signal learnReject()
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
                Text { text: "Dati Sensus"; color: "#f1f7fa"; font.pixelSize: 40 }
                Text { width: parent.width; wrapMode: Text.WordWrap; font.pixelSize: 22; color: "#b3c5ce"
                    text: "Lettura sperimentale • nessun dato simulato\nI byte non sono ancora associati a grandezze certe." }
                Rectangle {
                    width: parent.width; height: 86; radius: 12; color: "#1c303c"
                    Text {
                        anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                        color: "#e5f1f5"; font.pixelSize: 22
                        text: root.status === 0 ? "Non collegato" : root.status === 1 ? "Interfaccia disponibile • letture " + root.samples : root.status === 2 ? "Unità non riconosciuta come 3.2" : "Interfaccia non disponibile" }
                }
                Button { objectName: "connect"; width: parent.width; height: 70; label: "Leggi segnali"; base: "#176451"; live: root.status !== 1; onTapped: root.connectRequested() }
                Button { objectName: "openLearn"; width: parent.width; height: 70; label: "Modalità Learn"; onTapped: root.learning = true }
                Rectangle {
                    width: parent.width; height: 165; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 8
                        Text { text: "Campi candidati • da verificare"; color: "#f1c979"; font.pixelSize: 23 }
                        Text { objectName: "speedCandidateText"; text: "Velocità ipotizzata: " + root.speedCandidate + " km/h"; color: "#f1f7fa"; font.pixelSize: 22 }
                        Text { objectName: "gearCandidateText"; text: "Marcia ipotizzata, codice: " + root.gearCandidate; color: "#f1f7fa"; font.pixelSize: 22 }
                        Text { text: "Valori e unità non confermati sulla vettura"; color: "#b3c5ce"; font.pixelSize: 18 }
                    }
                }
                Rectangle {
                    width: parent.width; height: 260; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 8
                        Text { text: "CarSignal • 40 byte"; color: "#92d8c1"; font.pixelSize: 23 }
                        Text { objectName: "carData"; text: root.carData; color: "#f1f7fa"; font.family: "monospace"; font.pixelSize: 21; textFormat: Text.PlainText }
                    }
                }
                Rectangle {
                    width: parent.width; height: 155; radius: 12; color: "#192a35"
                    Column {
                        anchors { fill: parent; margins: 16 }
                        spacing: 8
                        Text { text: "Estensione • 14 byte"; color: "#92d8c1"; font.pixelSize: 23 }
                        Text { text: root.status === 1 && !root.extensionAvailable ? "Non disponibile" : root.extensionData; color: "#f1f7fa"; font.family: "monospace"; font.pixelSize: 21; textFormat: Text.PlainText }
                    }
                }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 20
                    text: "Posizione, batteria, autonomia e porte non sono ancora decodificate. Un campo letto non prova che il valore sia valido." }
                Button { width: parent.width; height: 65; visible: !root.full; label: "Schermo intero"; onTapped: root.wantsFullScreen() }
            }
        }
        Flickable {
            objectName: "learnScroll"; visible: root.learning; anchors.fill: parent; contentWidth: width; contentHeight: learnPanel.height + 35; clip: true
            Column {
                id: learnPanel; x: 20; y: 12; width: parent.width - 40; spacing: 12
                Text { text: "Learn • una funzione alla volta"; color: "#f1f7fa"; font.pixelSize: 30 }
                Row {
                    width: parent.width; spacing: 8
                    Button { objectName: "previousSensor"; width: 75; height: 65; label: "‹"; onTapped: root.learnSelect((root.learnSensor + 8) % 9) }
                    Rectangle { width: parent.width - 166; height: 65; radius: 10; color: "#1c303c"
                        Text { anchors.centerIn: parent; text: root.sensorNames[root.learnSensor]; color: "#f1f7fa"; font.pixelSize: 22 } }
                    Button { objectName: "nextSensor"; width: 75; height: 65; label: "›"; onTapped: root.learnSelect((root.learnSensor + 1) % 9) }
                }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 22
                    text: "Passo " + (root.learnPhase + 1) + " di 3 • " + root.learnRecords + " rilevazioni locali" }
                Text { objectName: "learnInstruction"; width: parent.width; wrapMode: Text.WordWrap; color: "#f1f7fa"; font.pixelSize: 24; text: root.learnInstruction() }
                Row {
                    visible: root.learnSensor === 8; width: parent.width; spacing: 8
                    Button { objectName: "fuelMinus"; width: 70; height: 60; label: "−"; onTapped: root.fuelLevel = Math.max(0, root.fuelLevel - 5) }
                    Text { width: parent.width - 250; height: 60; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter; color: "#f1f7fa"; font.pixelSize: 22; text: root.fuelLevel < 0 ? "Livello ignoto" : root.fuelLevel + "% indicato" }
                    Button { objectName: "fuelPlus"; width: 70; height: 60; label: "+"; onTapped: root.fuelLevel = root.fuelLevel < 0 ? 0 : Math.min(100, root.fuelLevel + 5) }
                    Button { width: 80; height: 60; pixels: 19; label: "Ignoto"; onTapped: root.fuelLevel = -1 }
                }
                Button { objectName: "capture"; width: parent.width; height: 70; label: "Registra questo stato"; base: "#176451"; live: root.status === 1 && !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnCapture(root.fuelLevel) }
                Button { objectName: "abortLearn"; visible: root.learnPhase > 0; width: parent.width; height: 60; label: "Interrompi questa sequenza"; live: !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnAbort() }
                Text { objectName: "learnFeedback"; width: parent.width; wrapMode: Text.WordWrap; color: root.learnMessage < 0 ? "#ffb4a9" : "#b3c5ce"; font.pixelSize: 21
                    text: root.learnMessage === -1 ? "Attiva prima Leggi segnali." : root.learnMessage === -2 || root.learnDamaged ? "Archivio non disponibile o incompleto: non aggiungo dati." : root.learnMessage === -3 ? "Livello non valido." : root.learnMessage === 1 ? "Rilevazione salvata localmente." : root.learnMessage === 2 ? "Sequenza salvata. I candidati richiedono altre prove." : root.learnMessage === 3 ? "Scelta salvata come tua ipotesi, da verificare." : root.learnMessage === 4 ? "Sequenza interrotta; lo storico resta." : root.learnMessage === 5 ? "Candidato scartato: scelta salvata nello storico." : "Registra solo a vettura ferma; nessuna associazione è automatica." }
                Text { objectName: "learnSummary"; width: parent.width; wrapMode: Text.WordWrap; color: "#f1c979"; font.pixelSize: 21; text: root.learnSummary }
                Text { visible: root.candidateCount > 0; width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 18
                    text: "Byte 0–39: CarSignal; 40–53: estensione. I bit sono indizi, non sensori confermati." }
                Row {
                    visible: root.candidateCount > 0 && root.learnPhase === 0; width: parent.width; spacing: 8
                    Button { objectName: "candidatePrev"; width: 65; height: 60; label: "‹"; onTapped: root.learnCandidate((root.candidateIndex + root.candidateCount - 1) % root.candidateCount) }
                    Text { width: parent.width - 146; height: 60; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter; color: "#f1f7fa"; font.pixelSize: 20
                        text: "Candidato " + (root.candidateIndex + 1) + "/" + root.candidateCount + " • byte " + Math.floor(root.candidateBit / 8) + ", bit " + (root.candidateBit % 8) }
                    Button { objectName: "candidateNext"; width: 65; height: 60; label: "›"; onTapped: root.learnCandidate((root.candidateIndex + 1) % root.candidateCount) }
                }
                Button { objectName: "confirmCandidate"; visible: root.candidateCount > 0 && root.learnPhase === 0; width: parent.width; height: 65; label: "Salva candidato scelto"; live: !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnConfirm() }
                Button { objectName: "rejectCandidate"; visible: root.candidateCount > 0 && root.learnPhase === 0; width: parent.width; height: 65; label: "Scarta candidato scelto"; live: !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnReject() }
                Text { visible: root.confirmedBit >= 0; width: parent.width; wrapMode: Text.WordWrap; color: "#f1c979"; font.pixelSize: 20
                    text: "Tua ipotesi salvata: byte " + Math.floor(root.confirmedBit / 8) + ", bit " + (root.confirmedBit % 8) + ". Da verificare." }
                Text { visible: root.rejectedBit >= 0; width: parent.width; wrapMode: Text.WordWrap; color: "#b3c5ce"; font.pixelSize: 20
                    text: "Ultimo candidato scartato: byte " + Math.floor(root.rejectedBit / 8) + ", bit " + (root.rejectedBit % 8) + "." }
                Button { objectName: "exportLearn"; width: parent.width; height: 70; label: "Esporta su USB"; live: root.learnRecords > 0 && !root.learnDamaged && root.learnExportStatus !== 1; onTapped: root.learnExport() }
                Text { objectName: "exportStatus"; width: parent.width; wrapMode: Text.WrapAnywhere; color: root.learnExportStatus < 0 ? "#ffb4a9" : "#b3c5ce"; font.pixelSize: 20
                    text: root.learnExportStatus === 1 ? "Esportazione in corso…" : root.learnExportStatus === 2 ? "Salvato su USB: " + root.learnExportPath : root.learnExportStatus === -1 ? "Nessuna USB rilevata." : root.learnExportStatus === -2 ? "Esportazione non riuscita; dati locali conservati." : "Il file contiene segnali grezzi. Controllalo prima di pubblicarlo." }
                Button { objectName: "backDashboard"; width: parent.width; height: 65; label: "Torna alla dashboard"; onTapped: root.learning = false }
            }
        }
    }
}
