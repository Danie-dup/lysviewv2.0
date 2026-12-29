#!/usr/bin/env python3
"""Drives the packaged page on a PC the way view/shell.cpp does on the unit.

  python build.py && python tests/test_page.py [folder for screenshots]

Needs PySide6. A PC has Qt 6, the unit Qt 5.1. test_unit.py runs the program itself."""
import os
import sys
import traceback

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QPoint, Qt, QUrl, qInstallMessageHandler  # noqa: E402
from PySide6.QtGui import QGuiApplication, QImage  # noqa: E402
from PySide6.QtQuick import QQuickItem, QQuickView  # noqa: E402
from PySide6.QtTest import QTest  # noqa: E402

PKG = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "pkg")
SHOTS = sys.argv[1] if len(sys.argv) > 1 else None
warnings, failed, commands, full = [], [], [], []


def broken(*what):                                             # else Qt keeps the program alive after an error
    traceback.print_exception(*what); sys.stdout.flush(); os._exit(1)


sys.excepthook = broken


def check(what, ok, seen=""):
    print(("ok    " if ok else "FAILED") + " " + what + ("" if ok else "   " + str(seen)))
    if not ok:
        failed.append(what)


app = QGuiApplication(sys.argv[:1])
qInstallMessageHandler(lambda kind, where, text: warnings.append(text))
view = QQuickView()
view.setResizeMode(QQuickView.SizeRootObjectToView)
view.resize(768, 1024)
view.setSource(QUrl.fromLocalFile(os.path.join(PKG, "qml", "main.qml")))
view.show()
root = view.rootObject()


def part(name, among=None):
    """by its name, also inside a Repeater, which findChild does not see"""
    for item in [root] if among is None else among.childItems():
        found = item if item.objectName() == name else part(name, item)
        if found: return found


root.command.connect(lambda what, value: commands.append((what, value)))
root.fullScreenAsked.connect(lambda: full.append(1))


def tell(**values):
    for k, v in values.items():
        root.setProperty(k, v)
    QTest.qWait(60)


def place(state):
    """what the test car's unit said for the home screen and for full view"""
    x, y, w, h, free = (8, 320, 748, 576, 499) if state == 3 else (10, 56, 748, 856, 56)
    tell(safeX=x, safeY=y, safeWidth=w, safeHeight=h, freeY=free, layoutState=state)


def look(name):
    """a screenshot, and whether every visible text and button is inside the app's place and clear of the others"""
    box, areas = part("box"), []
    inside = box.mapRectToScene(box.boundingRect())

    def walk(item):
        if not item.isVisible():
            return
        text = item.property("text")
        if text or item.property("label"):
            r = item.mapRectToScene(item.boundingRect())
            r.setWidth(min(r.width(), item.property("contentWidth") or r.width()))
            check("%s: inside: %s" % (name, text or item.property("label")), inside.contains(r) and not item.property("truncated"), r)
            areas.append((r, text or item.property("label")))
        if not item.property("label"):
            for c in item.childItems():
                walk(c)
    walk(box)
    for i, (a, s) in enumerate(areas):
        for b, t in areas[i + 1:]:
            if a.intersects(b):
                check("%s: '%s' and '%s' are apart" % (name, s, t), False, (a, b))
    if SHOTS:
        os.makedirs(SHOTS, exist_ok=True)
        view.grabWindow().save(os.path.join(SHOTS, name + ".png"))


def tap(name):
    item = part(name)
    QTest.mouseClick(view, Qt.LeftButton, Qt.NoModifier, item.mapToScene(QPoint(int(item.width() / 2), int(item.height() / 2))).toPoint())
    QTest.qWait(30)


detail = lambda stop: part(stop).property("detail")
note = lambda: part("note").property("text")
def did(what, *expected):
    """the commands since the last time"""
    check(what, commands == list(expected), commands); commands.clear()


place(3); look("home"); commands.clear()
tap("open"); check("Open full view asks the unit", full == [1])
place(4); look("nothing found yet")
tap("carplayTile"); did("CarPlay does nothing before the car's program is found")
tell(car=1); look("no iPhone")
tap("carplayTile"); did("CarPlay sets the size and waits for the iPhone", (1, 1), (2, 1))
tell(size=2); look("waiting"); check("which it says", "by itself" in note() and "Waiting" in detail("carplayTile"))
tell(car=2); look("ready"); check("ready", "iPhone connected" in detail("carplayTile") and note() == "")
tap("carplayTile"); did("one tap opens it", (2, 1))
tell(live=1); look("asking"); check("while it asks, the home page is not shown, only that it opens", part("opening").isVisible() and not part("carplayTile").isVisible()); tap("openingStop"); did("and a tap stops it", (2, 0))
tell(live=2, pictureHeight=856); look("live"); check("the page makes room", not part("carplayTile").isVisible() and not part("again").isVisible())
check("the picture of the processor is drawn over an opaque page", part("box").property("color").alpha() == 255)
tell(under=1); look("live, the car's decoder"); check("the car's decoder's picture lies under the window: the page is see-through, and nothing of it is shown", part("box").property("color").alpha() == 0 and not part("homePage").isVisible() and not part("carplayTile").isVisible())
tell(live=1); check("while it opens the page is not see-through: the first picture may not be there yet", part("box").property("color").alpha() == 255 and part("opening").isVisible()); tell(live=2)
tap("touch"); did("a finger on the picture is told at once, also over the car's decoder's picture", (3, 1))
tell(under=0)
tell(size=1, pictureHeight=480); look("live, small"); check("a small picture says how it gets large", part("again").isVisible() and part("again").property("y") > 188 + 480)
place(3); did("leaving full view ends it", (2, 0))
tell(live=0, pictureHeight=0); place(4); look("small"); check("and the dashboard is there again, with what is left to do", part("carplayTile").isVisible() and "connect it again" in note(), note())
tell(size=0); tap("carplayTile"); did("an iPhone that was there before: the size is set for the next time, and it opens", (1, 1), (2, 1))
for live, says in ((-1, "not found"), (-2, "did not answer"), (-3, "sent no picture"), (-4, "no second video decoder"), (-5, "own video decoder stopped")):
    tell(live=live); look("ended %d" % live)
    check("why it ended: " + says, says in note() and "try again" in detail("carplayTile"), note())
tap("carplayTile"); commands.clear(); tell(live=0, car=2, size=2)

# ---- the car: doors, windows, tyres (view/car.c) ----
check("no word from the car yet", "No word" in part("carTileDetail").property("text"))


def car_says(doors="22222", windows="11111", tyres=(220, 220, 220, 220), unit=(0, 0, 0), value=(85, 45, 70, 0), night=0):
    """the 23 numbers view/car.c sends: any, 14 now (doors/boot: 1 open 2 closed, windows/roof: 1 closed else open, tyres: a pressure value), 3 units, 4 values, night"""
    return " ".join(["1", *doors, *windows, *(str(t) for t in tyres), *(str(u) for u in unit), *(str(v) for v in value), str(night)])


tell(carSays=car_says()); check("judged at once, no baseline to learn first: all shut", "All shut" in part("carTileDetail").property("text"))
tap("carTile"); look("the car, all shut")
check("the car's page, all shut, and no 'Set as all shut' button any more", part("carPage").isVisible() and detail("doorStop") == "All shut" and detail("windowStop") == "All shut" and part("allShut") is None and part("learnAgain") is None)
check("the tyre values are shown on the car page", detail("tyreStop") == "Tyres: 220 220 220 220, no warning", detail("tyreStop"))
tell(carSays=car_says(doors="12222")); look("the car, a door open"); check("and an open door is named", detail("doorStop") == "Open: driver", detail("doorStop"))
tap("carBack"); check("on the home page too", "Open: driver" in part("carTileDetail").property("text") and "Open: driver" in part("date").property("text"))
tell(carSays=car_says(windows="01111")); look("the car, a window open"); check("a window open names it on its own line, without naming it in the summary", detail("windowStop") == "Open: driver" and "A window is open" in part("carTileDetail").property("text"), (detail("windowStop"), part("carTileDetail").property("text")))
tell(carSays=car_says(tyres=(180, 220, 220, 220))); look("the car, a tyre low"); check("the low tyre is named with its value", detail("tyreStop") == "Check: front left (180)", detail("tyreStop"))
tell(carSays=""); commands.clear()

# ---- the settings ----
tell(chosen=0b01100); tap("settingsButton"); look("settings"); on = lambda: [part("setting%d" % i).property("on") for i in (0, 1, 2, 3, 4, 5, 7)]      # the driver display, 6, is not a switch
check("the switches are as the program says", part("settingsPage").isVisible() and on() == [False, False, True, True, False, False, False], on())
# the decoder: the car's own, or the processor; the 9th setting, in the bit above the driver display's two
dim = lambda: [part(n).property("selected") for n in ("dimOff", "dimProbe", "dimOn")]
decoder = lambda: [part(n).property("selected") for n in ("decoderCar", "decoderCpu")]
check("the decoder row is there, and says the car's", part("decoderRow").isVisible() and decoder() == [True, False], decoder())
tap("decoderCpu"); did("the processor asks for 1 of the 9th setting", (28, 1)); tap("decoderCar"); did("the car's asks for 0", (28, 0))
tell(chosen=0b01100 | 1 << 9); look("settings, the processor decodes"); check("the processor is shown as chosen, and nothing else is disturbed", decoder() == [False, True] and on() == [False, False, True, True, False, False, False] and dim() == [True, False, False], (decoder(), on()))
tell(chosen=0b01100 | 1 << 9 | 2 << 6 | 1 << 8); check("the decoder, the driver display and open CarPlay at once are three things", decoder() == [False, True] and dim() == [False, False, True] and on()[-1], (decoder(), dim(), on())); tell(chosen=0b01100)
for i, to in enumerate((1, 1, 0, 0, 1, 1)): tap("setting%d" % i); did("switch %d asks for the other" % i, (20 + i, to))
tap("setting7"); did("open CarPlay at once asks to be on", (27, 1))
tell(chosen=0b110011); check("and follows", on() == [True, True, False, False, True, True, False], on())
tell(chosen=0b110011 | 1 << 8); look("settings, all on"); check("the switch after the driver display is a bit above its two", on() == [True, True, False, False, True, True, True], on()); tap("setting7"); did("and asks to be off", (27, 0))
check("before the first CarPlay there is nothing to tell", "15 seconds" in part("last").property("text")); tell(rate=195, took=28); look("settings, after CarPlay"); check("then it says how it went", "19.5 pictures a second" in part("last").property("text") and "28 ms" in part("last").property("text"))
# the driver display: off, probe, on; the third value is two bits of `chosen` (view/settings.c SET_DIM)
check("the driver display row is there, and says off", part("dim").isVisible() and dim() == [True, False, False], dim())
for n, (name, value) in enumerate((("dimProbe", 1), ("dimOn", 2), ("dimOff", 0))): tap(name); did("the driver display: %s asks for %d" % (name, value), (26, value))
tell(chosen=0b01100 | 1 << 6); check("probe is shown as chosen", dim() == [False, True, False], dim())
tell(chosen=0b01100 | 1 << 7); look("settings, driver display on"); check("on is shown as chosen", dim() == [False, False, True], dim())
tell(chosen=0b01100); check("and off again, with the switches as they were", dim() == [True, False, False] and on() == [False, False, True, True, False, False, False], (dim(), on()))
tell(chosen=0b01100 | 2 << 6 | 1 << 8); check("the driver display on and open CarPlay at once on do not disturb each other", dim() == [False, False, True] and on() == [False, False, True, True, False, False, True], (dim(), on())); tell(chosen=0b01100)
tap("settingsBack"); look("home, after CarPlay"); check("back to the home screen", part("homePage").isVisible() and part("settingsButton").isVisible())
# ---- the owner's picture of the car, from a stick ----
mine = os.path.join(os.path.dirname(PKG), "data", "car.png"); os.makedirs(os.path.dirname(mine), exist_ok=True)
def picture(w, h, name):
    p = QImage(w, h, QImage.Format_RGB32); p.fill(0xFF3A5A7A); p.save(mine); tell(photo=0); tell(photo=1); look(name)
    return part("ownPicture").property("paintedWidth"), part("ownPicture").property("paintedHeight"), part("carPicture").isVisible()
check("a wide one is seen whole", picture(1600, 800, "own car, wide") == (748, 374, False)); w, h, other = picture(900, 1900, "own car, tall"); check("of a tall one the middle", w == 748 and h > 490 and not other, (w, h, other))
open(mine, "wb").write(b"no picture"); said = len(warnings); tell(photo=0); tell(photo=1); check("one that cannot be read leaves the car that came with the app", part("carPicture").isVisible()); del warnings[said:]
os.remove(mine); tell(photo=0)
tell(rate=0, took=0, chosen=0b01100); commands.clear()

# ---- CarPlay opens by itself (main.qml autoStart) ----
AUTO = 1 << 8
tell(car=1, live=0, size=2, chosen=0b01100 | AUTO); place(4); commands.clear()
did("nothing opens without an iPhone")
tell(car=2); did("the iPhone connects while full view is open: CarPlay opens by itself", (2, 1))
tell(live=1); tell(live=2, pictureHeight=856); did("and is not started again while it runs")
tell(live=0, pictureHeight=0); did("the phone gave the screen back: not started again by itself")
tell(car=1); tell(car=2); did("the iPhone is connected anew: it opens again", (2, 1))
tell(live=1); tap("openingStop"); did("the stop while it opens ends it", (2, 0)); tell(live=0); did("and it is not started again by itself")
place(3); commands.clear(); place(4); did("full view entered anew: it opens again", (2, 1))
tell(live=1); tell(live=-3); did("a failure is not tried again by itself")
place(3); tell(live=0); commands.clear(); place(4); did("until full view is entered anew", (2, 1))
place(3); tell(live=0); tell(car=1); commands.clear(); tell(car=2); did("an iPhone that connects away from full view does not open it")
place(4); did("but full view does", (2, 1))
place(3); tell(live=0); tell(size=0); commands.clear(); place(4); did("a car that still has its own size sets ours for the next connection first, as the tile does", (1, 1), (2, 1))
place(3); tell(live=0, size=2); tell(chosen=0b01100); commands.clear(); place(4); did("with the setting off nothing opens")
tell(chosen=0b01100 | AUTO); did("turning it on, with the iPhone there in full view, opens it", (2, 1))
tell(live=0, size=2, chosen=0b01100); commands.clear()

# ---- the medium tile on the home screen (state 3): x 8, y 320, 748 x 576, all of it the app's (run 7) ----
reach = car_says(tyres=(220, 220, 220, 220), value=(85, 45, 0, 290))
text_of = lambda name: part(name).property("text")
place(3); tell(car=2, carSays=reach); look("medium tile")
check("the medium tile is there, and the dashboard is not", part("mediumTile").isVisible() and not part("homePage").isVisible())
check("it says how far the car goes, large", text_of("tileReach") == "290" and text_of("tileUnit") == "km to empty" and part("tileReach").property("font").pixelSize() >= 100, (text_of("tileReach"), text_of("tileUnit")))
check("how the car stands, and the iPhone", text_of("tileCarState") == "All shut" and text_of("tilePhoneState") == "iPhone connected")
check("and the car's picture", part("tileCar").isVisible())
check("one button, which says what it opens", part("open").isVisible() and part("open").property("label") == "Open CarPlay")
box_ = part("box"); button = part("open").mapRectToScene(part("open").boundingRect()); area = box_.mapRectToScene(box_.boundingRect())
check("the whole medium tile is the app's, from its top (y 320), and inside the place", area.top() == 320 and area.bottom() <= 896 and area.contains(button), (area, button))
full.clear(); commands.clear(); tap("open"); check("the button asks the unit for full view", full == [1] and not commands, (full, commands)); full.clear()
tell(carSays=car_says(doors="12222", value=(85, 45, 0, 290))); look("medium tile, a door open"); check("an open door is named", text_of("tileCarState") == "Open: driver", text_of("tileCarState"))
tell(car=1); look("medium tile, no iPhone"); check("no iPhone is said", text_of("tilePhoneState") == "Connect the iPhone")
tell(car=0, carSays=""); look("medium tile, nothing known"); check("nothing known yet: the name, and no word from the car", text_of("tileReach") == "CarPlay+" and not part("tileUnit").isVisible() and "No word" in text_of("tileCarState"), (text_of("tileReach"), text_of("tileCarState")))
tell(car=-1); check("a car that cannot do CarPlay says so, and the button still opens the app", "not available" in text_of("tilePhoneState") and part("open").property("label") == "Open full view")
tell(car=2, carSays=""); place(4); check("in full view the tile is gone", not part("mediumTile").isVisible() and not part("open").isVisible()); tell(car=2); commands.clear()

tell(live=0, size=0)
for car, says in ((-1, "out of reach"), (-2, "another CarPlay program")):
    tell(car=car); look("car %d" % car); check(says, says in note() and "Not available" in detail("carplayTile"), note()); tap("carplayTile"); did("and nothing can be pressed")
place(3); look("home, another car"); tell(car=2); look("home, iPhone")
tell(live=2); check("the picture is only for full view", part("open").isVisible())
warnings = [w for w in warnings if "Injection of parameters" not in w and "font family" not in w]      # Qt 6 wants another way to write it, which Qt 5.1 does not know
check("no warnings from the page", not warnings, warnings)
sys.exit(1 if failed else 0)
