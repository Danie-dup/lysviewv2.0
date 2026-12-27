// Lysview - the settings. Each is a bit of `chosen`, in the order of view/unit.h; view/settings.c keeps them. The last, the driver display,
// has two bits: chosen >> 6 & 3 is 0: off, 1: probe, 2: on.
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

    Column {
        x: 12; y: 96; width: parent.width - 24; spacing: 4
        Repeater {
            model: [
                ["Sharper picture", "1.5 times finer, but heavier. After a change, connect the iPhone again."],
                ["60 pictures a second", "If the processor keeps up. After a change, connect the iPhone again."],
                ["Two pictures at once", "Uses two processor cores. From the next CarPlay on."],
                ["Quickest drawing", "Tries three ways to draw, and keeps the fastest."],
                ["CarPlay first", "Before other programs, but not with three at once. From the next CarPlay on."],
                ["Three pictures at once", "Needs two at once. From the next CarPlay on. Off if the sound breaks."]
            ]
            Toggle {
                objectName: "setting" + index
                width: parent.width; height: 94; name: modelData[0]; detail: modelData[1]
                on: (page.chosen >> index & 1) === 1
                onTapped: page.asked(index, on ? 0 : 1)
            }
        }
        Rectangle {                                // the driver display: off, probe (only looks, and writes it in the log), on
            objectName: "dim"
            width: parent.width; height: 100; radius: 32; color: T.card
            Column {
                x: 28; width: parent.width - 28 - 300; spacing: 2
                anchors.verticalCenter: parent.verticalCenter
                Text { text: "Driver display"; color: T.text; font.pixelSize: 28 }
                Text { width: parent.width; text: "The next turn of the map, behind the wheel. Probe only looks."; color: T.text2; font.pixelSize: 22; wrapMode: Text.WordWrap }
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
    }
    Text { objectName: "last"; x: 40; y: 792; width: parent.width - 80; text: page.last; color: T.text2; font.pixelSize: 22; wrapMode: Text.WordWrap }
}
