// CarPlay+ - the settings. Each is a bit of `chosen`, in the order of view/unit.h; view/settings.c keeps them. The driver display (the 7th)
// has two bits: chosen >> 6 & 3 is 0: off, 1: probe, 2: on; the ones after it are one bit higher, see the third number of each row below. The decoder (the 9th, bit 9)
// is 0: the car's own, 1: the processor. Every row has one line of text, or two where it is 96 high, so that all fit: the page is 856 high.
import QtQuick 2.0
import "Theme.js" as T

Item {
    id: page
    property int chosen: 0
    property string last: ""                      // how the last CarPlay went
    signal asked(int which, int on)
    signal leaveAsked()

    Round { objectName: "settingsBack"; x: 12; y: 20; name: "Back"; picture: "back.png"; onTapped: page.leaveAsked() }
    Text { x: 104; y: 34; text: "Settings"; color: T.text; font.pixelSize: 38 }
    property int dim: chosen >> 6 & 3
    property int decoder: chosen >> 9 & 1

    Column {
        x: 12; y: 92; width: parent.width - 24; spacing: 3
        Repeater {
            model: [                               // name, what it does, which setting (view/unit.h), its bit of `chosen`
                ["Sharper picture", "Finer, but heavier. Reconnect the iPhone after.", 0, 0],
                ["60 pictures a second", "If the CPU keeps up. Reconnect the iPhone after.", 1, 1],
                ["Two pictures at once", "Uses two processor cores. From the next CarPlay on.", 2, 2],
                ["Quickest drawing", "Tries three ways to draw, keeps the fastest.", 3, 3],
                ["CarPlay first", "Before other programs. From the next CarPlay on.", 4, 4],
                ["Three pictures at once", "Needs two at once. Off if the sound breaks.", 5, 5],
                ["Open CarPlay at once", "In full view, as soon as the iPhone is connected.", 7, 8]
            ]
            Toggle {
                objectName: "setting" + modelData[2]
                width: parent.width; height: 70; name: modelData[0]; detail: modelData[1]
                on: (page.chosen >> modelData[3] & 1) === 1
                onTapped: page.asked(modelData[2], on ? 0 : 1)
            }
        }
        Rectangle {                                // the driver display: off, probe (only looks, and writes it in the log), on
            objectName: "dim"
            width: parent.width; height: 96; radius: 32; color: T.card
            Column {
                x: 28; width: parent.width - 28 - 300; spacing: 2
                anchors.verticalCenter: parent.verticalCenter
                Text { text: "Driver display"; color: T.text; font.pixelSize: 28 }
                Text { width: parent.width; text: "On: the iPhone's map while it guides a route. Probe only looks."; color: T.text2; font.pixelSize: 22; wrapMode: Text.WordWrap }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Repeater {
                    model: ["Off", "Probe", "On"]
                    Rectangle {
                        objectName: "dim" + modelData
                        property bool selected: page.dim === index
                        width: 88; height: 56; radius: 28
                        color: selected ? T.good : T.line
                        opacity: selected || press.pressed ? 1 : 0.7
                        Text { anchors.centerIn: parent; text: modelData; color: parent.selected ? T.onLight : T.text; font.pixelSize: 24 }
                        MouseArea { id: press; anchors.fill: parent; onClicked: page.asked(6, index) }
                    }
                }
            }
        }
        Rectangle {                                // the decoder: the car's own (an IHU 3.0 has one for this), or the processor
            objectName: "decoderRow"
            width: parent.width; height: 96; radius: 32; color: T.card
            Column {
                x: 28; width: parent.width - 28 - 340; spacing: 2
                anchors.verticalCenter: parent.verticalCenter
                Text { text: "Decoder"; color: T.text; font.pixelSize: 28 }
                Text { width: parent.width; text: "The car's frees the processor. The driver display needs the processor."; color: T.text2; font.pixelSize: 22; wrapMode: Text.WordWrap }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Repeater {
                    model: ["The car's", "The processor"]
                    Rectangle {
                        objectName: "decoder" + (index ? "Cpu" : "Car")
                        property bool selected: page.decoder === index
                        width: index ? 190 : 126; height: 56; radius: 28
                        color: selected ? T.good : T.line
                        opacity: selected || pressDecoder.pressed ? 1 : 0.7
                        Text { anchors.centerIn: parent; text: modelData; color: parent.selected ? T.onLight : T.text; font.pixelSize: 24 }
                        MouseArea { id: pressDecoder; anchors.fill: parent; onClicked: page.asked(8, index) }
                    }
                }
            }
        }
    }
    Text { objectName: "last"; x: 40; y: 806; width: parent.width - 80; text: page.last; color: T.text2; font.pixelSize: 22; wrapMode: Text.WordWrap }
}
