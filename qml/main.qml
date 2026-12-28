// Lysview - the home screen with the car and its apps, the settings, a browser, a game, and the place for the iPhone's picture.
//
// The window covers all 768 x 1024 pixels, see-through; view/shell.cpp sets the properties below. 748 x 856 of it are the app's in
// full view. view/screen.c draws the iPhone's picture over this page.
import QtQuick 2.0
import "Theme.js" as T

Item {
    id: plane
    width: 768; height: 1024

    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int freeY: 0                         // on the home screen a banner of the unit covers what is above
    property int layoutState: 0                   // 3: a place on the home screen, 4: full view
    property int car: 0                           // the car's CarPlay program. -2: another one than we know, -1: out of reach, 0: not found yet, 1: there, 2: with an iPhone
    property int size: 0                          // 0: the car's own, 1: full once the iPhone is unplugged, 2: full
    property int live: 0                          // 0: no, 1: the iPhone is asked, 2: its picture is there, below 0: why it ended
    property int pictureHeight: 0                 // of the iPhone's picture while it is on the screen
    signal fullScreenAsked()
    signal command(int what, int value)           // 1: the full size, from the iPhone's next connection on; 2: show CarPlay, 0 ends it; 3: a finger comes down on it; 8: everything in the car is shut now; 10 to 18: the browser (view/web.h); from 20 on: a setting
    property int chosen: 0                        // the settings, a bit for each: see Settings.qml
    property int rate: 0                          // of the last CarPlay: pictures in ten seconds, and ms that each took; 0: not known
    property int took: 0
    property int photo: 0                         // 1: data/car.png is the owner's own picture of the car
    property string carSays: ""                   // view/car.c, see Car.qml
    property int webState: 0                      // the browser's, see Browser.qml
    property int webProgress: 0
    property int webTyping: 0
    property string webUrl: ""
    property string webTitle: ""
    property bool large: size === 1 || size === 2 // what is wanted
    property bool full: layoutState === 4
    property bool tileOn: (chosen >> 9 & 1) === 1  // "CarPlay in the tile": the setting after "open CarPlay at once"
    property bool onScreen: full || (layoutState === 3 && tileOn)      // CarPlay is kept and its picture is drawn: in full view, or in the half tile on the home screen
    property bool showing: onScreen && live === 2
    property date now: new Date()
    Timer { interval: 2000; repeat: true; triggeredOnStart: true; running: true; onTriggered: plane.now = new Date() }
    Theme { id: theme }

    property string page: "home"                  // what full view shows: "home", "car", "settings", "game", "web"
    onPageChanged: if (page !== "web") browser.close()
    onShowingChanged: if (showing) page = "home"
    function go(site) { page = "web"; browser.open(site) }
    onFullChanged: {
        if (full) { autoAllowed = true; autoStart() }       // full view entered anew
        else page = "home"                                  // so the app always opens on its home screen
    }
    onOnScreenChanged: if (!onScreen) command(2, 0)         // away from full view and the tile (or the tile is turned off): CarPlay ends

    // "Open CarPlay at once": in full view with an iPhone connected, CarPlay starts as if the tile was tapped. It is not started again after it was
    // started, stopped or given up, until the iPhone is connected anew or full view is entered anew.
    property bool autoOpen: (chosen >> 8 & 1) === 1
    property bool autoAllowed: true
    property int liveWas: 0
    function openCarplay() {                      // what a tap on the CarPlay tile does when nothing is shown
        if (!plane.large) plane.command(1, 1)
        plane.waiting = plane.car === 1
        plane.command(2, 1)
    }
    function autoStart() {
        if (!autoOpen || !autoAllowed || !full || car !== 2 || live > 0) return
        autoAllowed = false
        openCarplay()
    }
    onAutoOpenChanged: autoStart()
    onLiveChanged: {
        if (full && car === 2 && liveWas > 0 && live <= 0) autoAllowed = false       // it ended, by a tap, by the phone, or because it failed; not because the iPhone was unplugged
        liveWas = live
    }

    property string why: live === -1 ? "The car's CarPlay picture was not found." : live === -2 ? "The car's CarPlay program did not answer."
                       : live === -3 ? "The iPhone sent no picture." : live === -4 ? "The car has no second video decoder." : ""
    property string carplay: {
        if (car === -2) return "This car has another CarPlay program."
        if (car === -1) return "The car's CarPlay program is out of reach."
        if (live === 1) return "Asking the iPhone. Tap to stop."
        if (live < 0) return why + " Tap to retry."
        if (car === 0) return "Looking for the car's CarPlay program."
        if (car === 1) return waiting ? "Connect the iPhone. CarPlay opens by itself." : "Connect the iPhone, then tap here."
        return size === 2 ? "Tap to open."
             : "Opens small. Reconnect the iPhone for full view."
    }
    property bool waiting: false                  // CarPlay was tapped before the iPhone was there
    onCarChanged: { if (car !== 1) waiting = false; if (car !== 2) autoAllowed = true; autoStart() }

    Rectangle {
        id: box
        objectName: "box"
        visible: plane.safeWidth > 0
        x: plane.safeX; y: plane.freeY
        width: plane.safeWidth; height: plane.safeY + plane.safeHeight - plane.freeY
        clip: true
        color: T.surface

        Item {
            anchors.fill: parent
            visible: !plane.showing
            Text {
                objectName: "clock"
                x: 36; y: 18; visible: !plane.full
                text: Qt.formatTime(plane.now, "hh:mm"); color: T.text; font.pixelSize: 64
            }
            Text {
                objectName: "heading"
                x: 36; y: 28; visible: plane.full && plane.page === "game"
                text: "Lights off"; color: T.text; font.pixelSize: 38
            }
            Item {
                id: home
                objectName: "homePage"
                anchors.fill: parent
                visible: plane.full && plane.page === "home"
                // the layout of Zephyre195's Lysview 2.0 dashboard: the car in the middle, CarPlay and the car's state below it, the apps in a bar
                Image { objectName: "carPicture"; x: 0; y: 20; width: parent.width; height: 490; source: "car.png"; visible: ownPicture.status !== Image.Ready }
                Item {                                  // any picture: a wide one is seen whole, of a tall one the middle; it fades into the page above and below
                    y: 20; width: parent.width; height: 490; clip: true
                    visible: ownPicture.status === Image.Ready
                    Image {
                        id: ownPicture
                        objectName: "ownPicture"
                        anchors.fill: parent; cache: false; sourceSize.width: 748
                        source: plane.photo ? "../../data/car.png" : ""
                        fillMode: implicitWidth * height > implicitHeight * width ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                    }
                    Rectangle { y: Math.max(0, (490 - ownPicture.paintedHeight) / 2) - 1; width: parent.width; height: 60; gradient: Gradient { GradientStop { position: 0; color: T.surface } GradientStop { position: 1; color: T.surface0 } } }
                    Rectangle { y: Math.min(490, (490 + ownPicture.paintedHeight) / 2) - 59; width: parent.width; height: 60; gradient: Gradient { GradientStop { position: 0; color: T.surface0 } GradientStop { position: 1; color: T.surface } } }
                }
                Text { objectName: "homeClock"; x: 36; y: 26; text: Qt.formatTime(plane.now, "hh:mm"); color: T.text; font.pixelSize: 40 }
                Row {                                   // how the car stands, else the date
                    objectName: "status"
                    anchors.horizontalCenter: parent.horizontalCenter; y: 36; spacing: 10
                    Rectangle { width: 10; height: 10; radius: 5; visible: carPage.known; color: carPage.wrong ? T.warn : T.good; anchors.verticalCenter: parent.verticalCenter }
                    Text { objectName: "date"; text: carPage.summary || Qt.formatDate(plane.now, "dddd d MMMM"); color: T.text2; font.pixelSize: 24 }
                }
                Rectangle {
                    x: parent.width - width - 14; y: 15; width: 72; height: 72; radius: 36; color: settingsPress.pressed ? T.line : "transparent"
                    objectName: "settingsButton"
                    Image { anchors.centerIn: parent; width: 44; height: 44; source: "settings.png" }
                    MouseArea { id: settingsPress; anchors.fill: parent; onClicked: plane.page = "settings" }
                }
                Text {                                  // what the CarPlay tile has no room for
                    objectName: "note"
                    x: 54; width: parent.width - 108; y: 542 - height; visible: text !== ""
                    horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; color: T.text; font.pixelSize: 24
                    text: plane.car === -2 ? "This car has another CarPlay program. Nothing was changed."
                        : plane.car === -1 ? "The car's CarPlay program is out of reach. Nothing was changed."
                        : plane.live < 0 ? plane.why
                        : plane.car === 1 && plane.waiting ? "Connect the iPhone. CarPlay opens here by itself."
                        : plane.car === 2 && plane.size !== 2 ? "Opens small for now. For full view, unplug the iPhone and connect it again." : ""
                }
                Rectangle {
                    id: carplayTile
                    objectName: "carplayTile"
                    property string detail: plane.car < 0 ? "Not available" : plane.live === 1 ? "Tap to stop" : plane.live < 0 ? "Tap to try again"
                                          : plane.car === 0 ? "One moment" : plane.car === 2 ? "iPhone connected" : plane.waiting ? "Waiting for iPhone" : "Connect iPhone"
                    signal tapped()
                    x: 24; y: 556; width: 344; height: 140; radius: 34
                    enabled: plane.car > 0
                    opacity: enabled ? 1 : 0.5
                    color: carplayPress.pressed ? T.lightDown : T.light
                    Text { x: 30; y: 28; text: "CarPlay"; color: T.onLight; font.pixelSize: 38; font.weight: Font.DemiBold }
                    Text { x: 30; y: 80; text: carplayTile.detail; color: T.onLight2; font.pixelSize: 23 }
                    Rectangle {
                        x: 262; y: 42; width: 56; height: 56; radius: 28; color: T.onLight
                        Image { anchors.centerIn: parent; width: 28; height: 28; source: plane.live === 1 ? "stop.png" : "forward.png" }
                    }
                    MouseArea { id: carplayPress; anchors.fill: parent; onClicked: parent.tapped() }
                    onTapped: {
                        plane.autoAllowed = false             // whatever the tap does, it is the user's: it is not done again by itself
                        if (plane.live === 1) { plane.command(2, 0); return }
                        plane.openCarplay()
                    }
                }
                Rectangle {                             // doors, windows and tyres; to empty, when the car says it
                    objectName: "carTile"
                    signal tapped()
                    x: 380; y: 556; width: 344; height: 140; radius: 34
                    color: carPress.pressed ? T.line : T.card
                    Text { id: miles; objectName: "miles"; x: 30; anchors.verticalCenter: parent.verticalCenter; visible: carPage.reach > 0; text: carPage.reach; color: T.text; font.pixelSize: carPage.reach > 999 ? 60 : 80; font.weight: Font.Light }
                    Text { x: miles.x + miles.width + 12; y: 36; visible: carPage.reach > 0; text: carPage.far; color: T.text; font.pixelSize: 28 }
                    Text { x: miles.x + miles.width + 12; y: 72; visible: carPage.reach > 0; text: "to empty"; color: T.text2; font.pixelSize: 23 }
                    Text { x: 30; y: 32; visible: carPage.reach <= 0; text: "The car"; color: T.text; font.pixelSize: 34 }
                    Text { objectName: "carTileDetail"; x: 30; y: 80; width: 250; elide: Text.ElideRight; visible: carPage.reach <= 0; text: !carPage.there ? "No word yet" : carPage.known ? (carPage.summary || "All shut") : "Doors and tyres"; color: carPage.wrong ? T.warn : T.text2; font.pixelSize: 23 }
                    Image { x: 296; y: 57; width: 26; height: 26; opacity: .6; source: "forward.png" }
                    MouseArea { id: carPress; anchors.fill: parent; onClicked: parent.tapped() }
                    onTapped: plane.page = "car"
                }
                Rectangle {
                    x: 24; y: 708; width: parent.width - 48; height: 124; radius: 34; color: T.card
                    Row {
                        id: bar
                        anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                        property real one: width / 5
                        Shortcut { objectName: "webTile"; width: bar.one; height: bar.height; name: "Browser"; picture: "web.png"; onTapped: plane.page = "web" }
                        Shortcut { objectName: "newsTile"; width: bar.one; height: bar.height; name: "News"; picture: "news.png"; onTapped: plane.go("https://www.bbc.co.uk/news") }
                        Shortcut { objectName: "wikiTile"; width: bar.one; height: bar.height; name: "Wikipedia"; picture: "wiki.png"; onTapped: plane.go("https://en.m.wikipedia.org/wiki/Main_Page") }
                        Shortcut { objectName: "rateTile"; width: bar.one; height: bar.height; name: plane.rate > 0 ? Math.round(plane.rate / 10) + " a second" : "Settings"; picture: "settings.png"; onTapped: plane.page = "settings" }
                        Shortcut { objectName: "gameTile"; width: bar.one; height: bar.height; name: "Lights off"; picture: "game.png"; onTapped: plane.page = "game" }
                    }
                }
            }
            Item {                                      // the car page
                objectName: "carPage"
                anchors.fill: parent
                visible: plane.full && plane.page === "car"
                Round { objectName: "carBack"; x: 12; y: 20; name: "Back"; picture: "back.png"; onTapped: plane.page = "home" }
                Text { x: 104; y: 34; text: "The car"; color: T.text; font.pixelSize: 38 }
                Image { x: parent.width - width - 12; y: 96; width: 400; height: 262; source: "car.png"; fillMode: Image.PreserveAspectFit; visible: ownPicture.status !== Image.Ready }
                Car { id: carPage; objectName: "car"; anchors.fill: parent; says: plane.carSays; onLearn: plane.command(8, 1) }
                Key {
                    objectName: "learnAgain"; x: 30; y: 372; width: 290; visible: carPage.known
                    label: "Set again"; onTapped: plane.command(8, 1)
                }
            }
            Settings {
                objectName: "settingsPage"
                anchors.fill: parent
                visible: plane.full && plane.page === "settings"
                chosen: plane.chosen
                last: plane.rate > 0 ? "The last CarPlay: " + (plane.rate / 10).toFixed(1) + " pictures a second" + (plane.took > 0 ? ", " + plane.took + " ms to decode each." : ".") : "After 15 seconds of CarPlay it says here how smooth it was."
                onAsked: plane.command(20 + which, on)
                onLeaveAsked: plane.page = "home"
            }
            Text {
                objectName: "score"
                x: 36; y: 142; width: parent.width - 72; visible: plane.full && plane.page === "game"
                color: T.text2; font.pixelSize: 24
                text: game.won ? "All off after " + game.moves + " taps." : "A tap also turns the lights next to it. Taps: " + game.moves
            }
            Lights {
                id: game
                objectName: "game"
                x: 36; y: 192; width: parent.width - 72; height: 500
                visible: plane.full && plane.page === "game"
            }
            Browser {
                id: browser
                objectName: "browser"
                anchors.fill: parent
                visible: plane.full && plane.page === "web"
                state_: plane.webState; progress: plane.webProgress; typing: plane.webTyping === 1; url: plane.webUrl; title: plane.webTitle
                onCommand: plane.command(what, value)
                onLeaveAsked: plane.page = "home"
            }
            Text {
                x: 40; y: 122; width: parent.width - 80; visible: !plane.full
                color: T.text2; font.pixelSize: 28; wrapMode: Text.WordWrap
                text: plane.car === 2 ? "The iPhone is connected." : plane.car < 0 ? "This car's CarPlay cannot be used." : "Connect the iPhone for CarPlay."
            }
            Row {
                id: keys
                x: 36; spacing: 16
                anchors.bottom: parent.bottom; anchors.bottomMargin: 36
                Key { objectName: "back"; visible: plane.full && plane.page === "game"; width: (box.width - 72 - 16) / 2; label: "Home"; onTapped: plane.page = "home" }
                Key { objectName: "newGame"; visible: plane.full && plane.page === "game"; width: (box.width - 72 - 16) / 2; label: "New game"; strong: game.won; onTapped: game.begin() }
                Key { objectName: "open"; visible: !plane.full; width: box.width - 72; label: "Open full view"; strong: true; onTapped: plane.fullScreenAsked() }
            }
        }

        Text {
            objectName: "again"
            x: 40; width: parent.width - 80
            anchors.bottom: parent.bottom; anchors.bottomMargin: 36
            visible: plane.full && plane.showing && plane.large && plane.pictureHeight > 0 && plane.pictureHeight < 600
            color: T.text2; font.pixelSize: 24; wrapMode: Text.WordWrap
            text: "Unplug the iPhone and connect it again for the full size."
        }
        // In full view a finger on the picture goes to the iPhone. In the tile a tap only opens full view: the unit turns its home screen's pages
        // with swipes there, so no touch goes on to the iPhone from the tile.
        MouseArea { objectName: "touch"; anchors.fill: parent; enabled: plane.showing; onPressed: if (plane.full) plane.command(3, 1); onClicked: if (!plane.full) plane.fullScreenAsked() }
    }
}
