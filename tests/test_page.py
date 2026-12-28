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
tell(live=1); look("asking"); tap("carplayTile"); did("while it asks, a tap stops it", (2, 0))
tell(live=2, pictureHeight=856); look("live"); check("the page makes room", not part("carplayTile").isVisible() and not part("again").isVisible())
tap("touch"); did("a finger on the picture is told at once", (3, 1))
tell(size=1, pictureHeight=480); look("live, small"); check("a small picture says how it gets large", part("again").isVisible() and part("again").property("y") > 188 + 480)
place(3); did("leaving full view ends it", (2, 0))
tell(live=0, pictureHeight=0); place(4); look("small"); check("and the dashboard is there again, with what is left to do", part("carplayTile").isVisible() and "connect it again" in note(), note())
tell(size=0); tap("carplayTile"); did("an iPhone that was there before: the size is set for the next time, and it opens", (1, 1), (2, 1))
for live, says in ((-1, "not found"), (-2, "did not answer"), (-3, "sent no picture"), (-4, "no second video decoder")):
    tell(live=live); look("ended %d" % live)
    check("why it ended: " + says, says in note() and "try again" in detail("carplayTile"), note())
tap("carplayTile"); commands.clear(); tell(live=0, car=2, size=2)

tap("gameTile"); look("game"); game = part("game")
lit = lambda: [bool(v) for v in game.property("lit").toVariant()]
before = lit(); check("some lights are on", any(before))
tap("light12"); check("a tap turns the light and its four neighbours", [i for i in range(25) if lit()[i] != before[i]] == [7, 11, 12, 13, 17], lit())
now = lit(); tap("light4"); check("in a corner only two", [i for i in range(25) if lit()[i] != now[i]] == [3, 4, 9])
part("newGame"); tap("newGame"); check("a new game counts from 0", game.property("moves") == 0)
near = lambda i: [i] + [i - 1] * (i % 5 > 0) + [i + 1] * (i % 5 < 4) + [i - 5] * (i > 4) + [i + 5] * (i < 20)
start, ways = lit(), None
for first in range(32):                                        # the first row's taps decide all others
    l, taps = start[:], [i for i in range(5) if first >> i & 1]
    for i in taps:
        for k in near(i): l[k] = not l[k]
    for i in range(5, 25):
        if l[i - 5]:
            taps.append(i)
            for k in near(i): l[k] = not l[k]
    if not any(l): ways = taps; break
check("every game can be won", ways is not None, start)
for i in ways or []: tap("light%d" % i)
look("game won"); check("and says so", game.property("won") and part("score").property("text") == "All off after %d taps." % len(ways or []))
tap("back"); check("back from the game", part("carplayTile").isVisible())
did("the game tells the unit nothing")
# ---- the car: doors, windows, tyres (view/car.c) ----
check("no word from the car yet", "No word" in part("carTileDetail").property("text"))
shut = "1 0 " + "1 " * 10 + "0 " * 4 + "0 " * 14 + "0 0 0 85 45 70 0 0"
tell(carSays=shut); check("before it knows what shut is, it asks", "Doors and tyres" in part("carTileDetail").property("text"))
tap("carTile"); look("the car, not set"); check("the car's page", part("carPage").isVisible() and part("allShut").isVisible())
tap("allShut"); did("all shut is told to the program", (8, 1))
known = "1 1 " + "1 " * 10 + "0 " * 4 + "1 " * 10 + "0 " * 4 + "0 0 0 85 45 70 0 0"
tell(carSays=known); look("the car, all shut"); check("then all is shut", detail("doorStop") == "All shut" and detail("windowStop") == "All shut" and part("learnAgain").isVisible())
tell(carSays=known.replace("1 1 1", "1 1 2", 1)); look("the car, a door open"); check("and an open door is named", detail("doorStop") == "Open: driver", detail("doorStop"))
tap("carBack"); check("on the home page too", "Open: driver" in part("carTileDetail").property("text") and "Open: driver" in part("date").property("text"))
tell(carSays=""); commands.clear()

# ---- the settings ----
tell(chosen=0b01100); tap("settingsButton"); look("settings"); on = lambda: [part("setting%d" % i).property("on") for i in (0, 1, 2, 3, 4, 5, 7, 8)]      # the driver display, 6, is not a switch
check("the switches are as the program says", part("settingsPage").isVisible() and on() == [False, False, True, True, False, False, False, False], on())
for i, to in enumerate((1, 1, 0, 0, 1, 1)): tap("setting%d" % i); did("switch %d asks for the other" % i, (20 + i, to))
tap("setting7"); did("open CarPlay at once asks to be on", (27, 1)); tap("setting8"); did("CarPlay in the tile asks to be on", (28, 1))
tell(chosen=0b110011); check("and follows", on() == [True, True, False, False, True, True, False, False], on())
tell(chosen=0b110011 | 1 << 8 | 1 << 9); look("settings, all on"); check("the switches after the driver display are a bit above its two", on() == [True, True, False, False, True, True, True, True], on()); tap("setting7"); did("and ask to be off", (27, 0)); tap("setting8"); did("each", (28, 0))
check("before the first CarPlay there is nothing to tell", "15 seconds" in part("last").property("text")); tell(rate=195, took=28); look("settings, after CarPlay"); check("then it says how it went", "19.5 pictures a second" in part("last").property("text") and "28 ms" in part("last").property("text"))
# the driver display: off, probe, on; the third value is two bits of `chosen` (view/settings.c SET_DIM)
dim = lambda: [part(n).property("selected") for n in ("dimOff", "dimProbe", "dimOn")]
check("the driver display row is there, and says off", part("dim").isVisible() and dim() == [True, False, False], dim())
for n, (name, value) in enumerate((("dimProbe", 1), ("dimOn", 2), ("dimOff", 0))): tap(name); did("the driver display: %s asks for %d" % (name, value), (26, value))
tell(chosen=0b01100 | 1 << 6); check("probe is shown as chosen", dim() == [False, True, False], dim())
tell(chosen=0b01100 | 1 << 7); look("settings, driver display on"); check("on is shown as chosen", dim() == [False, False, True], dim())
tell(chosen=0b01100); check("and off again, with the switches as they were", dim() == [True, False, False] and on() == [False, False, True, True, False, False, False, False], (dim(), on()))
tell(chosen=0b01100 | 2 << 6 | 1 << 8); check("the driver display on and open CarPlay at once on do not disturb each other", dim() == [False, False, True] and on() == [False, False, True, True, False, False, True, False], (dim(), on())); tell(chosen=0b01100)
tap("settingsBack"); look("home, after CarPlay"); check("the home screen too", part("homePage").isVisible() and part("rateTile").property("name") == "20 a second")
# ---- the owner's picture of the car, from a stick ----
mine = os.path.join(os.path.dirname(PKG), "data", "car.png"); os.makedirs(os.path.dirname(mine), exist_ok=True)
def picture(w, h, name):
    p = QImage(w, h, QImage.Format_RGB32); p.fill(0xFF3A5A7A); p.save(mine); tell(photo=0); tell(photo=1); look(name)
    return part("ownPicture").property("paintedWidth"), part("ownPicture").property("paintedHeight"), part("carPicture").isVisible()
check("a wide one is seen whole", picture(1600, 800, "own car, wide") == (748, 374, False)); w, h, other = picture(900, 1900, "own car, tall"); check("of a tall one the middle", w == 748 and h > 490 and not other, (w, h, other))
open(mine, "wb").write(b"no picture"); said = len(warnings); tell(photo=0); tell(photo=1); check("one that cannot be read leaves the car that came with the app", part("carPicture").isVisible()); del warnings[said:]
os.remove(mine); tell(photo=0)
tap("rateTile"); check("which leads to the settings", part("settingsPage").isVisible()); tap("settingsBack"); tell(rate=0, took=0, chosen=0b01100); commands.clear()

# ---- the browser: what it tells Web.exe ----
def typed(text):
    for c in text: tap("space" if c == " " else "dot" if c == "." else "slash" if c == "/" else "key" + c)


def opened():
    """the address in the commands since the last time, if they are: open with the height, the characters, go"""
    c = [x for x in commands if x[0] != 18]; commands.clear()
    ok = len(c) > 2 and c[0] == (10, 656) and c[-1] == (12, 0) and all(w == 11 for w, _ in c[1:-1])
    return "".join(chr(v) for _, v in c[1:-1]) if ok else c


says_ = lambda: part("says").property("text") if part("says").isVisible() else ""
commands.clear()
tap("webTile"); look("browser, start"); check("the browser opens on its own page, and nothing is started", part("site0").isVisible() and not commands, commands)
tap("addressLine"); look("browser, address"); check("the keyboard is there", part("board").isVisible() and not part("bar").isVisible())
typed("bbc.co.uk/news"); check("what is typed is seen", part("address").property("text") == "bbc.co.uk/news", part("address").property("text"))
typed("x"); tap("backspace"); commands.clear(); tap("enter"); check("an address is opened, safely", (o := opened()) == "https://bbc.co.uk/news", o)
tell(webState=1); look("browser, starting"); check("it says that it starts", "Starting" in says_())
tell(webState=2, webProgress=40, webUrl="https://bbc.co.uk/news", webTitle="Home - BBC News"); look("browser, loading"); tap("reload"); did("the round button stops it", (17, 3))
tell(webState=3); look("browser, page"); check("the page has its name", part("address").property("text") == "Home - BBC News"); tap("reload"); did("or loads it again", (17, 2))
at = lambda x, y: QPoint(10 + x, 56 + 100 + y)
QTest.mouseClick(view, Qt.LeftButton, Qt.NoModifier, at(300, 200)); did("a tap goes to the page, counted from its corner", (13, 300 << 16 | 200), (15, 300 << 16 | 200))
QTest.mousePress(view, Qt.LeftButton, Qt.NoModifier, at(300, 400)); QTest.mouseMove(view, at(300, 250)); QTest.mouseRelease(view, Qt.LeftButton, Qt.NoModifier, at(300, 250)); QTest.qWait(30)
check("a swipe too", commands[0] == (13, 300 << 16 | 400) and (14, 300 << 16 | 250) in commands and commands[-1] == (15, 300 << 16 | 250), commands); commands.clear()
for name, n in (("webBack", 0), ("webForward", 1), ("up", 4), ("down", 5)): tap(name); did(name, (17, n))
tell(webTyping=1); look("browser, typing"); did("the page waits for text: the keyboard comes, and the page gets less room", (18, 380))
typed("ab"); tap("shift"); tap("keyc"); tap("space"); tap("backspace"); did("keys go to the page", *[(16, ord(c)) for c in "abC \b"])
tap("signs"); look("browser, signs"); tap("key@"); did("signs too", (16, 64)); tap("signs")
tap("enter"); did("enter puts the keyboard away", (16, 13), (18, 656)); check("it is away", not part("board").isVisible()); tell(webTyping=0); commands.clear()
tell(webState=-1); look("browser, failed"); check("a page that does not open says so", "did not open" in says_()); tap("reload"); did("and can be tried again", (17, 2))
tell(webState=-2); look("browser, ended"); check("a browser that ends says so", "stopped" in says_()); tap("reload"); check("and is started again on the same page", (o := opened()) == "https://bbc.co.uk/news", o)
tap("sites"); did("Sites ends the page", (10, 0)); tell(webState=0); check("and shows the start", part("site0").isVisible())
for words, goes in (("volvo v90", "https://html.duckduckgo.com/html/?q=volvo%20v90"), ("volvo", "https://html.duckduckgo.com/html/?q=volvo")):
    tap("addressLine"); typed(words); commands.clear(); tap("enter"); check("words are searched: " + words, (o := opened()) == goes, o); tap("sites")
tap("home"); check("leaving the browser ends it", (10, 0) in commands and part("webTile").isVisible(), commands); commands.clear()
tap("wikiTile"); check("a tile opens its site", (o := opened()) == "https://en.m.wikipedia.org/wiki/Main_Page", o)
tell(webState=3); place(3); check("leaving full view ends it too", (10, 0) in commands, commands); place(4)
tap("newsTile"); opened(); tell(live=2); check("CarPlay's picture has the place", not part("browser").isVisible() and (10, 0) in commands, commands); tell(live=0, webState=0, webUrl="", webTitle=""); commands.clear()

# ---- CarPlay opens by itself (main.qml autoStart) ----
AUTO = 1 << 8
tell(car=1, live=0, size=2, chosen=0b01100 | AUTO); place(4); commands.clear()
did("nothing opens without an iPhone")
tell(car=2); did("the iPhone connects while full view is open: CarPlay opens by itself", (2, 1))
tell(live=1); tell(live=2, pictureHeight=856); did("and is not started again while it runs")
tell(live=0, pictureHeight=0); did("the phone gave the screen back: not started again by itself")
tell(car=1); tell(car=2); did("the iPhone is connected anew: it opens again", (2, 1))
tell(live=1); tap("carplayTile"); did("the tile's stop ends it", (2, 0)); tell(live=0); did("and it is not started again by itself")
place(3); commands.clear(); place(4); did("full view entered anew: it opens again", (2, 1))
tell(live=1); tell(live=-3); did("a failure is not tried again by itself")
place(3); tell(live=0); commands.clear(); place(4); did("until full view is entered anew", (2, 1))
place(3); tell(live=0); tell(car=1); commands.clear(); tell(car=2); did("an iPhone that connects away from full view does not open it")
place(4); did("but full view does", (2, 1))
place(3); tell(live=0); tell(size=0); commands.clear(); place(4); did("a car that still has its own size sets ours for the next connection first, as the tile does", (1, 1), (2, 1))
place(3); tell(live=0, size=2); tell(chosen=0b01100); commands.clear(); place(4); did("with the setting off nothing opens")
tell(chosen=0b01100 | AUTO); did("turning it on, with the iPhone there in full view, opens it", (2, 1))
tell(live=0, size=2, chosen=0b01100); commands.clear()

# ---- CarPlay in the tile (main.qml onScreen, view/shell.cpp place_in_tile) ----
TILE = 1 << 9
tell(car=2, size=2, live=2, pictureHeight=856, chosen=0b01100 | TILE); place(4); commands.clear(); full.clear()
place(3); look("tile, live"); did("the home button with the tile on: CarPlay is not ended")
check("the tile shows the picture's place, with no button, clock or words over it", part("box").property("y") == 499 and not part("open").isVisible() and not part("clock").isVisible() and not part("again").isVisible())
tap("touch"); did("a tap in the tile passes nothing to the iPhone"); check("it opens full view", full == [1], full); full.clear()
place(4); did("full view again: nothing changes, and CarPlay goes on"); check("the picture is there", not part("carplayTile").isVisible())
tap("touch"); did("in full view a finger is told at once, as before", (3, 1))
place(3); tell(live=1, pictureHeight=0); look("tile, asking"); did("while it asks in the tile nothing is ended"); check("and the way to full view is there", part("open").isVisible())
tell(live=2, pictureHeight=856); tell(chosen=0b01100); did("turning the tile off while CarPlay is in it ends it", (2, 0)); tell(live=0, pictureHeight=0)
check("then the tile is as before", part("open").isVisible())
tell(chosen=0b01100 | TILE, live=2, pictureHeight=856); commands.clear(); place(2); did("closing the tile ends it", (2, 0)); tell(live=0, pictureHeight=0); place(3)
tell(chosen=0b01100, live=2, pictureHeight=856); place(4); commands.clear(); place(3); did("with the tile off the home button ends it, as before", (2, 0))
tell(live=0, pictureHeight=0, chosen=0b01100); place(4); commands.clear(); full.clear()

tell(live=0, size=0)
for car, says in ((-1, "out of reach"), (-2, "another CarPlay program")):
    tell(car=car); look("car %d" % car); check(says, says in note() and "Not available" in detail("carplayTile"), note()); tap("carplayTile"); did("and nothing can be pressed")
place(3); look("home, another car"); tell(car=2); look("home, iPhone")
tell(live=2); check("the picture is only for full view", part("open").isVisible())
warnings = [w for w in warnings if "Injection of parameters" not in w and "font family" not in w]      # Qt 6 wants another way to write it, which Qt 5.1 does not know
check("no warnings from the page", not warnings, warnings)
sys.exit(1 if failed else 0)
