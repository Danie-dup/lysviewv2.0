// CarPlay+ - what the car says about itself (view/car.c): doors, windows, tyres, fuel and trip. From Zephyre195's Lysview 2.0 (GPL 2.0).
import QtQuick 2.0

Item {
    id: car
    property string says: ""                      // any word, 14 numbers now, 3 units, 4 values, night
    property var n: says === "" ? [] : says.split(" ").map(Number)
    property bool there: n.length === 23 && n[0] === 1
    property var units: [["l/100 km", "km/l", "mpg", "mpg (US)"], ["km/h", "mph"], ["km", "mi"]]

    // the owner's own reading of a car with everything shut and the tyres at their normal pressure: doors and the boot (car_more.part[0..4]):
    // 1 open, 2 closed. windows and the roof (part[5..9]): 1 closed, anything else open. Judged directly - no baseline needs to be learned first.
    function openPart(i) { return i < 5 ? n[1 + i] === 1 : n[1 + i] !== 1 }
    function named(from, count, names) {
        var o = []
        for (var i = 0; i < count; i++) if (openPart(from + i)) o.push(names[i])
        return o
    }
    property var doors: there ? named(0, 5, ["driver", "front passenger", "behind driver", "behind passenger", "boot"]) : []
    property var windows: there ? named(5, 5, ["driver", "front passenger", "behind driver", "behind passenger", "roof"]) : []
    // tyres (car_info.tyre[0..3], n[11..14]): a pressure value - below 200 is a warning for that tyre, 0 is not known (no warning)
    property var tyreValues: there ? [n[11], n[12], n[13], n[14]] : [0, 0, 0, 0]
    property var tyreNames: ["front left", "front right", "rear left", "rear right"]
    property var tyres: {
        var o = []
        for (var i = 0; i < 4; i++) if (there && tyreValues[i] > 0 && tyreValues[i] < 200) o.push(tyreNames[i])
        return o
    }
    property string tyreLine: {
        if (!there) return "No word from the car yet"
        var bad = []
        for (var i = 0; i < 4; i++) if (tyreValues[i] > 0 && tyreValues[i] < 200) bad.push(tyreNames[i] + " (" + tyreValues[i] + ")")
        return bad.length ? "Check: " + bad.join(", ") : "Tyres: " + tyreValues.join(" ") + ", no warning"
    }
    function tell(count, list, fine, bad) {
        if (!there) return "No word from the car yet"
        return list.length === 0 ? fine : list.length > 2 ? bad + list.length + " of " + count : bad + list.join(", ")
    }
    property string summary: !there ? "" : doors.length ? tell(5, doors, "", "Open: ") : windows.length ? "A window is open" : tyres.length ? "Check the tyres" : low ? "Low fuel" : "All shut"

    function amount(value, unit, scale) { return n[18 + value] > 0 && n[18 + value] < 10000 && units[unit][n[15 + unit]] ? (n[18 + value] / scale).toFixed(scale > 1 ? 1 : 0) + " " + units[unit][n[15 + unit]] : "" }
    // shortcut: whether the car sends tenths is not known, and seen from the average: nobody drives 30 L/100 km or 100 MPG.
    property int tenths: there && n[18] > (n[15] > 1 ? 100 : 30) ? 10 : 1
    property bool day: there && n[22] === 0
    property bool low: reach > 0 && reach < (far === "mi" ? 50 : 80)
    // what is worth a message, as behind the wheel (view/gauge.c); a window is not
    property string alarm: doors.length === 1 ? ({ "driver": "Driver's door is open", "front passenger": "Passenger's door is open", "behind driver": "Door behind you is open", "behind passenger": "Rear passenger's door is open", "boot": "Boot is open" })[doors[0]]
                         : doors.length ? doors.length + " doors are open" : tyres.length ? "Check the " + tyres[0] + " tyre" : low ? "Low fuel" : ""
    property bool wrong: low || doors.length + windows.length + tyres.length > 0
    property int reach: amount(3, 2, 1) ? n[21] : 0         // how far it goes, 0: not known
    property string far: reach ? units[2][n[17]] : ""
    property string fuelNow: there ? amount(2, 0, tenths) : ""
    property string fuel: there ? amount(0, 0, tenths) : ""
    property string speed: there ? amount(1, 1, 1) : ""

    Text { id: number; objectName: "left"; x: 30; y: 120; visible: car.reach > 0; text: car.reach; color: theme.text; font.pixelSize: car.reach > 999 ? 118 : 148; font.weight: Font.Light }
    Text {
        objectName: "leftUnit"
        x: 36; y: 290; width: 290; wrapMode: Text.WordWrap; color: theme.text2; font.pixelSize: 26
        text: car.reach ? (car.far === "mi" ? "miles to empty" : "km to empty") : car.there ? "" : "No word from the car yet"
    }
    Panel {
        y: 372
        Stop { objectName: "doorStop"; aside: true; name: "Doors and boot"; reached: car.there; warn: car.doors.length > 0; detail: car.tell(5, car.doors, "All shut", "Open: ") }
        Stop { objectName: "windowStop"; aside: true; name: "Windows and roof"; reached: car.there; warn: car.windows.length > 0; detail: car.tell(5, car.windows, "All shut", "Open: ") }
        Stop { objectName: "tyreStop"; aside: true; name: "Tyres"; reached: car.there; warn: car.tyres.length > 0; detail: car.tyreLine }
        Stop { objectName: "fuelStop"; aside: true; name: "Fuel use now"; detail: car.fuelNow || "Not told" }
        Stop { objectName: "tripStop"; aside: true; name: "Average"; last: true; detail: car.fuel && car.speed ? car.fuel + " at " + car.speed : car.fuel || car.speed || "Not told" }
    }
}
