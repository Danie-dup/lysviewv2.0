// CarPlay+ - the colours for the parts that came from Zephyre195's Lysview 2.0 (Car, Panel, Stop): the same as Theme.js, as an object that
// main.qml has as `theme`, which every other file sees. Change them in Theme.js and here together.
import QtQuick 2.0
import "Theme.js" as T

QtObject {
    property color surface: T.surface
    property color card: T.card
    property color line: T.line
    property color text: T.text
    property color text2: T.text2
    property color good: T.good
    property color warn: T.warn
}
