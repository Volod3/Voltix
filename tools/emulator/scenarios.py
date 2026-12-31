# Сценарії для shoot.py: кожен починається з головного меню (("set","home",1)).
# Головне меню: Games(0) Settings(1) Other(2).
# Пункти меню беруться за назвою просто з коду прошивки — перестановка в меню не ламає сценарії.
import os, re
_SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../src/apps")


def _names(file, array):
    t = open(os.path.join(_SRC, file), encoding="utf-8").read()
    if os.environ.get("BOARD") == "wroom": t = re.sub(r"^#if (?:defined\(BOARD_ULTRA\)|HAS_PSRAM)[^\n]*\n(.*?)^#endif", "", t, flags=re.S | re.M)
    return re.findall(r'^\s*\{"([^"]+)"', re.search(re.escape(array) + r"\[\] = \{(.*?)^\};", t, re.S | re.M).group(1), re.M)


H = [("set", "home", 1), ("wait", 400)]


def _idx(l, name):                                # на світлій платі деяких пунктів немає — тоді перший рядок
    return l.index(name) if name in l or os.environ.get("BOARD") != "wroom" else 0


def other(name):
    i = _idx(_names("launcher.cpp", "APPS"), name)
    return H + [("key", "right"), ("key", "right"), ("key", "a"), ("wait", 300)] + [("key", "down", 120)] * i + [("key", "a"), ("wait", 500)]


def tool(name):
    i = _idx(_names("tools_app.cpp", "TOOLS"), name)
    return other("Tools") + [("key", "down", 120)] * i + [("key", "a"), ("wait", 700)]


def web(name, prev=None):                          # список Internet пам'ятає вибраний рядок, тож ідемо від попереднього
    t = open(os.path.join(_SRC, "internet_app.cpp"), encoding="utf-8").read()
    i = re.findall(r'"([^"]+)"', re.search(r"HOME_NAMES\[\] = \{(.*?)\};", t).group(1))
    i = i.index(name) - (i.index(prev) if prev else 0)
    return other("Internet") + [("key", "down", 120)] * i + [("key", "a"), ("wait", 600)]


def game(i):
    if i: i = i + 1 - (os.environ.get("BOARD") == "wroom")          # 0 — Arduboy (на WROOM немає), далі тека My games, і лише потім ігри
    return H + [("key", "a"), ("wait", 300)] + [("key", "down", 150)] * i + [("key", "a"), ("wait", 1200)]


ACCEPT = [("set", "enter", 1)]                 # «Enter» фізичної клавіатури: підтвердити набраний текст

def _ask(text): return [("key", "a"), ("wait", 400), ("type", text)]


_MEDIA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "media")          # по одному файлу кожного виду

SCENARIOS = [
  ("menu", H + [("shot", "main"), ("key", "right", 90), ("shot", "moving"), ("wait", 60), ("shot", "moving2"), ("wait", 700), ("key", "left"), ("wait", 700), ("key", "right"), ("wait", 300), ("shot", "settings"), ("key", "right"), ("wait", 300), ("shot", "other"),
                ("key", "up"), ("wait", 700), ("shot", "top"), ("key", "left"), ("wait", 400), ("shot", "top_bt")]),
  ("games", H + [("key", "a"), ("wait", 500), ("shot", "list")]
            + game(1) + [("shot", "snake"), ("key", "a"), ("wait", 900), ("shot", "snake_play")]
            + game(2) + [("shot", "pong"), ("key", "a"), ("wait", 900), ("shot", "pong_play"), ("hold", "up", 400), ("wait", 3000), ("shot", "pong_rally"), ("key", "b"), ("wait", 300), ("shot", "pong_pause"), ("key", "b"), ("wait", 100)]
            + game(2) + [("key", "down"), ("key", "down"), ("key", "a"), ("wait", 300), ("shot", "online_lobby"), ("key", "a"), ("wait", 400), ("shot", "online_wait"), ("wait", 1500), ("shot", "online_play")]
            + game(3) + [("shot", "space"), ("key", "a"), ("wait", 1400), ("shot", "space_play")]
            + game(4) + [("shot", "arkanoid"), ("key", "a"), ("wait", 350), ("shot", "arkanoid_drop"), ("wait", 900), ("key", "a"), ("wait", 1500), ("shot", "arkanoid_play"), ("hold", "left", 500), ("shot", "arkanoid_left"), ("key", "b"), ("wait", 500), ("shot", "arkanoid_pause"),
              ("key", "a"), ("wait", 26000), ("shot", "arkanoid_over"), ("key", "b")]
            + game(5) + [("wait", 2500), ("shot", "hopper"), ("key", "a"), ("wait", 1500), ("shot", "hopper_play")]
            + game(6) + [("shot", "flappy"), ("wait", 1300), ("shot", "flappy_menu2"), ("key", "a"), ("wait", 500), ("shot", "flappy_ready"), ("key", "a", 600), ("key", "a", 600), ("key", "a", 600), ("shot", "flappy_play"), ("wait", 3200), ("shot", "flappy_over"), ("key", "b"), ("wait", 600),
              ("key", "right"), ("wait", 300), ("key", "a"), ("wait", 500), ("shot", "flappy_two_ready"), ("key", "a", 500), ("key", "a", 300), ("key", "up", 300), ("shot", "flappy_two"), ("wait", 4500), ("shot", "flappy_two_over"), ("key", "b"), ("wait", 600),
              ("key", "right"), ("key", "a"), ("wait", 400), ("key", "a"), ("wait", 2500), ("shot", "flappy_net"), ("wait", 1500), ("shot", "flappy_net2")]),
  ("long", [("file", "/Дуже довга назва мого файлу з відпустки 2026.txt", "Довгий рядок тексту, який не вміщається на екрані і має переноситись"),
             ("file", "/a_really_long_picture_name_from_my_phone.bmp", "x"), ("file", "/notes/довга нотатка про все на світі.txt", "привіт"),
             ("file", "/arduboy/Super_Extra_Long_Arduboy_Game_Name_v1.2.3.hex", ":00000001FF")]
            + other("Files") + [("shot", "list"), ("key", "down"), ("key", "down"), ("key", "down"), ("shot", "names"), ("hold", "a", 900), ("shot", "menu")]
            + [("key", "down")] * 3 + [("shot", "menu_end"), ("key", "a"), ("wait", 500), ("shot", "delete"), ("key", "b"), ("key", "b")]
            + other("Calculator") + [("key", "left"), ("key", "left"), ("key", "up")] + [("key", "a", 100)] * 28 + [("shot", "calc_long"), ("key", "right"), ("key", "right"), ("key", "down"), ("key", "a"), ("wait", 300), ("shot", "calc_eq")]
            + other("Notes") + [("shot", "notes")] + game(0) + [("wait", 500), ("shot", "arduboy")]),
  ("pause", [("file", "/arduboy/Demo.hex", ":00000001FF")] + game(0) + [("wait", 500), ("key", "a"), ("wait", 4000), ("shot", "play"), ("hold", "a+b", 1200), ("wait", 700), ("shot", "menu"),
             ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "shot"), ("key", "up"), ("key", "a"), ("wait", 700), ("shot", "list_asleep"), ("key", "a"), ("wait", 600), ("shot", "again"),
             ("hold", "a+b", 1200), ("wait", 600), ("key", "b"), ("wait", 700), ("shot", "resumed"), ("hold", "a+b", 1200), ("wait", 500), ("key", "up"), ("shot", "last_row"), ("key", "a"), ("wait", 700), ("shot", "quit")]),
  ("myapps", [("file", "/apps/Loop.vap", "--[[ GameOS app\nname = Endless loop\n]]\nfunction update(dt) while true do end end\n"),
              ("file", "/apps/Bad.vap", "--[[ GameOS app\nname = Bad code\n]]\nfunction draw()\n  text(1, 1, nothing.x)\nend\n"),
              ("file", "/apps/Evil.vap", "--[[ GameOS app\nname = Greedy\n]]\nlocal t = {}\nsetmetatable(_G, {__index = function() error('gotcha') end})\nfunction update() for i = 1, 1e9 do t[#t + 1] = string.rep('x', 1000) .. i end end\n"),
              ("file", "/apps/Pins.vap", "--[[ GameOS app\nname = No permission\n]]\nfunction update() pin_write(1, 1) end\n")]
             + other("My apps") + [("shot", "list"), ("key", "a"), ("wait", 600), ("shot", "err_code"), ("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 5000), ("shot", "err_loop"), ("key", "b"), ("wait", 300),
                ("key", "down"), ("key", "a"), ("wait", 5000), ("shot", "err_memory"), ("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 600), ("shot", "err_perm"), ("key", "b"), ("wait", 300)]),
  ("newapp", sum([other("My apps") + [("key", "up"), ("key", "a"), ("wait", 400)] + [("key", "down")] * k + [("shot", "new"), ("key", "a"), ("wait", 500), ("shot", "name")] + ACCEPT + [("wait", 500), ("shot", "created"), ("key", "a"), ("wait", 700), ("shot", "ask" if k == 2 else "run")]
                    + ([("key", "up"), ("key", "a"), ("wait", 900), ("shot", "run")] if k == 2 else [("key", "a"), ("key", "a"), ("hold", "right", 700), ("shot", "play"), ("wait", 1500), ("shot", "play2")]) + [("hold", "b", 1500), ("wait", 600), ("shot", "left")] for k in range(3)], [])),
  ("tanks", game(7) + [("wait", 700), ("shot", "title"), ("key", "a"), ("wait", 500), ("shot", "start"), ("hold", "right", 800), ("key", "a"), ("wait", 150), ("shot", "shot"), ("hold", "up", 900), ("key", "a"), ("wait", 900), ("shot", "play"), ("hold", "a+right", 1500), ("shot", "play2"), ("wait", 4000), ("shot", "later"), ("key", "b"), ("wait", 400), ("shot", "pause"), ("key", "b"), ("wait", 60000), ("shot", "over"), ("key", "b"), ("wait", 400),
              ("key", "right"), ("key", "right"), ("wait", 200), ("key", "a"), ("wait", 300), ("key", "a"), ("wait", 2500), ("hold", "a+up", 900), ("shot", "online")]),
  ("clip", [("file", "/alpha.txt", "hello world"), ("file", "/box/one.txt", "1"), ("file", "/box/two.txt", "2")] + other("Files") + [("hold", "a", 700), ("wait", 300), ("key", "down"), ("key", "down"), ("shot", "menu"), ("key", "a"), ("wait", 300), ("shot", "copied"), ("wait", 1500), ("hold", "a", 700), ("wait", 300), ("key", "up"), ("shot", "paste"), ("key", "a"), ("wait", 500), ("shot", "pasted"), ("wait", 1500),
              ("key", "a"), ("wait", 500), ("shot", "inside"), ("hold", "a", 700), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 600), ("key", "a"), ("wait", 500), ("key", "up"), ("key", "up"), ("shot", "kb_text"), ("hold", "a", 600), ("wait", 400), ("shot", "kb_menu"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "phrases"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "kb_done")]),
  ("space2", game(3) + [("wait", 500), ("shot", "title"), ("key", "a"), ("wait", 700), ("shot", "enter"), ("wait", 900), ("shot", "enter2"), ("wait", 1500), ("hold", "a+left", 700), ("shot", "play")] + [("hold", "a+right", 900), ("hold", "a+left", 900)] * 3 + [("shot", "fight")] + [("hold", "a+right", 900), ("hold", "a+left", 900)] * 6
              + [("shot", "fight2"), ("key", "b"), ("wait", 400), ("shot", "pause"), ("key", "b"), ("wait", 300)] + [("hold", "a+right", 900), ("hold", "a+left", 900)] * 8 + [("shot", "later"), ("wait", 40000), ("shot", "over")]),
  ("snake2", game(1) + [("key", "right", 60), ("shot", "mode_slide"), ("wait", 400), ("key", "right"), ("wait", 300), ("shot", "title"), ("key", "a"), ("wait", 300), ("shot", "ready"), ("wait", 900), ("key", "down"), ("wait", 40), ("shot", "turn"), ("wait", 60), ("shot", "turn2"), ("key", "b"), ("wait", 400), ("shot", "pause"), ("key", "a"), ("wait", 3000), ("shot", "dead"), ("wait", 1800), ("shot", "over"), ("key", "b"), ("wait", 500),
              ("key", "right"), ("wait", 300), ("shot", "robot"), ("key", "a"), ("wait", 1900), ("shot", "robot_play"), ("key", "down"), ("key", "left"), ("wait", 1500), ("shot", "robot_play2"), ("wait", 24000), ("shot", "robot_over"), ("key", "b"), ("wait", 400), ("key", "right"), ("wait", 300), ("key", "a"), ("wait", 1700), ("shot", "duel"), ("key", "a", 60), ("wait", 200), ("shot", "duel2"), ("hold", "a+b", 100), ("wait", 500), ("shot", "duel_pause")]),
  ("savers", sum([[("set", "saver", k), ("set", "ss", 1), ("wait", 6000 if k == 2 else 900), ("shot", "s%d" % k), ("wait", 1500), ("shot", "s%d_b" % k), ("wait", 3300), ("shot", "s%d_c" % k)] for k in range(2, 9)], [])),
  ("saverset", H + [("key", "right"), ("key", "a"), ("wait", 500), ("key", "down"), ("key", "a"), ("wait", 500)] + [("key", "up", 140)] * 6 + [("wait", 300), ("shot", "rows")] + [("key", "up", 140)] * 2 + [("wait", 300), ("shot", "rows2")]
               + sum([[("set", "saver", k), ("set", "ss", 1), ("wait", 1600), ("shot", "s%d" % k), ("wait", 1500), ("shot", "s%d_b" % k), ("key", "b", 120), ("wait", 500)] for k in (0, 7, 1)], [])),
  ("alarm", other("Timer") + [("set", "timer", 5), ("wait", 200), ("shot", "run"), ("set", "saver", 0), ("set", "ss", 1), ("wait", 2000), ("shot", "saver"), ("wait", 3100), ("shot", "ring_in"), ("wait", 400), ("shot", "ring"), ("wait", 6000), ("shot", "ring_ago"), ("key", "right"), ("wait", 300), ("shot", "more"), ("wait", 5000), ("shot", "saver_left"), ("set", "ss", 0),
             ("wait", 56000), ("shot", "again"), ("key", "a"), ("wait", 500), ("shot", "stopped")]
            + game(1) + [("key", "a"), ("wait", 700), ("shot", "game"), ("set", "timer", 1), ("wait", 1400), ("shot", "game_ring"), ("wait", 400), ("key", "a"), ("wait", 200), ("shot", "count"), ("wait", 1300), ("shot", "game_on")]
            + [("file", "/box.txt", "1")] + other("Files") + [("key", "down"), ("hold", "a", 700), ("wait", 200), ("key", "up"), ("key", "up"), ("key", "a"), ("wait", 500), ("shot", "dialog"), ("set", "timer", 1), ("wait", 1400), ("shot", "dialog_ring"), ("wait", 400), ("key", "a"), ("wait", 600), ("shot", "dialog_back")]),
  ("alarm2", [("file", "/arduboy/Demo.hex", ":00000001FF")] + game(0) + [("wait", 300), ("key", "a"), ("wait", 4000), ("shot", "game"), ("set", "timer", 1), ("wait", 1500), ("shot", "ring"), ("wait", 300), ("key", "a"), ("wait", 700), ("shot", "back"), ("key", "a"), ("wait", 700), ("shot", "resumed")]),
  ("notify", sum([H + [("set", "saver", k), ("set", "ss", 1), ("wait", 2500), ("set", "notify", 1), ("wait", 250), ("shot", "s%d" % k), ("wait", 700), ("shot", "s%d_b" % k), ("wait", 4000), ("shot", "s%d_after" % k), ("set", "ss", 0), ("key", "b", 120), ("wait", 300)] for k in (0, 2, 1, 7)], [])
              + [("set", "ss", 1), ("wait", 2500), ("set", "notify", 1), ("wait", 700), ("key", "a", 120), ("wait", 700), ("shot", "opened")] + [("set", "ss", 0)] + game(1) + [("key", "a"), ("wait", 900), ("set", "notify", 1), ("wait", 700), ("shot", "in_game")]),
  ("saver", [("wait", 300000), ("shot", "saver"), ("wait", 700), ("shot", "saver2"), ("wait", 5000), ("shot", "saver3"), ("key", "a", 120), ("shot", "wake"), ("wait", 600), ("shot", "awake")]),
  ("apps", other("Tools") + [("shot", "tools")] + other("Internet") + [("shot", "internet")] + other("Files") + [("shot", "files")]
           + other("Wi-Fi") + [("shot", "wifi")] + other("Bluetooth") + [("shot", "bt")] + other("Calculator") + [("shot", "calc")]
           + other("Timer") + [("shot", "timer")] + other("Stopwatch") + [("shot", "stopwatch")] + other("Flashlight") + [("shot", "flash")]
           + other("Battery") + [("wait", 800), ("shot", "battery"), ("wait", 1800), ("shot", "battery_says"), ("key", "right"), ("wait", 500), ("shot", "battery_info"), ("key", "right"), ("key", "right"), ("wait", 500), ("shot", "battery_amps"), ("set", "charge", 1)] + other("Battery") + [("wait", 2500), ("shot", "battery_charge"), ("set", "charge", 0), ("set", "battery", 8)] + other("Battery") + [("wait", 9000), ("shot", "battery_low"), ("set", "battery", 75)] + other("About") + [("wait", 1200), ("shot", "about")]),
  ("tools", tool("IR remotes") + [("shot", "ir_remotes")] + tool("IR learn") + [("shot", "ir_learn"), ("set", "ir", 1), ("wait", 300), ("shot", "ir_learn_got")]
            + tool("IR receiver") + [("set", "ir", 1), ("wait", 300), ("shot", "ir_rx")]
            + tool("TV-B-Gone") + [("shot", "tv"), ("key", "a"), ("wait", 1500), ("shot", "tv_sending"), ("key", "a"), ("wait", 300), ("shot", "tv_paused")]
            + tool("RGB LED") + [("shot", "rgb"), ("key", "right", 60), ("shot", "rgb_moving"), ("wait", 500), ("shot", "rgb_next")]
            + tool("LED strip") + [("shot", "strip"), ("key", "down"), ("key", "right"), ("key", "right"), ("wait", 300), ("shot", "strip_fx"), ("key", "up"), ("hold", "right", 2500), ("shot", "strip_long")]
            + tool("Servo") + [("wait", 400), ("shot", "servo_wire"), ("key", "right"), ("wait", 60), ("shot", "servo_move"), ("wait", 500), ("shot", "servo_moved"), ("key", "a"), ("wait", 500), ("shot", "servo"), ("hold", "right", 700), ("shot", "servo_right"), ("hold", "a", 700), ("wait", 900), ("shot", "servo_auto")]
            + tool("GPIO") + [("wait", 500), ("shot", "gpio_in"), ("key", "down"), ("key", "a"), ("wait", 500), ("key", "a"), ("wait", 400), ("key", "a"), ("wait", 300), ("shot", "gpio_out"), ("key", "down"), ("wait", 1200), ("shot", "gpio_pwm"), ("key", "right"), ("wait", 300), ("shot", "gpio_next")]
            + tool("Wi-Fi air") + [("shot", "air_start"), ("wait", 4000), ("shot", "air"), ("key", "left"), ("key", "left"), ("key", "left"), ("wait", 300), ("shot", "air_channel")]
            + tool("Recorder") + [("shot", "recorder")]
            + tool("Melodies") + [("shot", "melody"), ("key", "a"), ("wait", 1500), ("shot", "melody_play")]),
  ("bt", other("Bluetooth") + [("shot", "menu"), ("key", "a"), ("wait", 300), ("shot", "bt_on"), ("key", "down"), ("key", "a"), ("wait", 600), ("shot", "mouse_waiting"), ("set", "ble", 1), ("wait", 400),
                     ("shot", "mouse"), ("hold", "right", 500), ("shot", "mouse_moving"), ("set", "home", 1), ("wait", 100)]
         + other("Bluetooth") + [("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "media"), ("key", "a"), ("wait", 50), ("shot", "media_play")]
         + other("Bluetooth") + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "keys")]
         + other("Bluetooth") + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 800), ("shot", "phrases")] + [("set", "ble", 0)]
         + other("Bluetooth") + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 1200), ("shot", "host_list"), ("key", "a"), ("wait", 400), ("shot", "host_connected"), ("hold", "b", 1200), ("wait", 300)]),
  ("wifi", other("Wi-Fi") + [("shot", "main"), ("key", "right", 90), ("shot", "moving"), ("wait", 60), ("shot", "moving2"), ("wait", 700), ("key", "left"), ("wait", 700), ("key", "up"), ("wait", 300), ("shot", "focus_toggle"), ("key", "a"), ("wait", 500), ("shot", "ap_on"),
            ("key", "down"), ("wait", 300), ("key", "a"), ("wait", 800), ("shot", "scanning"), ("wait", 1800), ("shot", "list"),
            ("key", "a"), ("wait", 500), ("shot", "info"), ("key", "b"), ("key", "down"), ("key", "down"), ("hold", "a", 1000), ("wait", 300), ("shot", "connect_open"),
            ("wait", 2600), ("shot", "connected"), ("wait", 2200), ("shot", "status"), ("key", "b"), ("wait", 500), ("shot", "main_connected")]),
  ("settings", H + [("key", "right"), ("key", "a"), ("wait", 500), ("shot", "cats")]
               + [("key", "a"), ("wait", 500), ("shot", "quick")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "display")]
               + [("key", "down"), ("key", "a"), ("wait", 120), ("shot", "toggle_anim"), ("wait", 400), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key","down"), ("wait", 400), ("shot", "display_scrolled")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "sound")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "games")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "connections")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "led")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "controls")]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "battery")]
               + [("key", "down"), ("key", "a"), ("wait", 500), ("shot", "calibrate")] + H + [("key", "right"), ("key", "a"), ("wait", 500), ("key", "up"), ("wait", 300), ("shot", "last_cat"), ("key", "a"), ("wait", 500), ("shot", "system")]
               + [("hold", "b", 400), ("wait", 0), ("shot", "hold_sheet")]),
  ("about", other("About") + [("wait", 150), ("shot", "logo_in"), ("wait", 1500), ("shot", "logo"), ("key", "a"), ("wait", 60), ("shot", "logo_wave"), ("key", "right"), ("wait", 1000), ("shot", "model0"), ("wait", 1000), ("shot", "model1"), ("hold", "up", 400), ("wait", 700), ("shot", "model2"), ("wait", 1000), ("shot", "model3"),
             ("key", "a", 90), ("key", "a", 90), ("wait", 60), ("shot", "dizzy"), ("key", "a", 60), ("key", "a", 60), ("key", "a", 60), ("wait", 300), ("shot", "dizzy_found"), ("key", "right"), ("wait", 500), ("shot", "author"), ("wait", 420), ("shot", "author2"), ("wait", 880), ("shot", "author3"),
             ("key", "right"), ("wait", 700), ("shot", "inside"), ("wait", 650), ("shot", "inside_turn"), ("wait", 700), ("shot", "inside2"), ("key", "right"), ("wait", 150), ("shot", "device_in"), ("wait", 1500), ("shot", "device"), ("key", "right"), ("wait", 1200), ("shot", "net"), ("key", "right"), ("wait", 700), ("shot", "keys"),
             ("key", "right"), ("wait", 200), ("shot", "secrets_in"), ("wait", 1000), ("shot", "secrets"), ("wait", 4000), ("shot", "secrets2"), ("key", "right"), ("wait", 5000), ("shot", "credits"), ("wait", int(os.environ.get("CREDITS", "6500"))), ("shot", "credits2"), ("wait", 500), ("shot", "end"), ("wait", 500), ("shot", "end2"), ("wait", 700), ("shot", "end3")]),
  ("ai", other("AI chat") + [("shot", "empty"), ("key", "down"), ("wait", 300), ("shot", "idea"), ("key", "a"), ("wait", 200), ("shot", "sent"), ("wait", 300), ("shot", "thinking"), ("wait", 900), ("shot", "typing"),
          ("wait", 3000), ("shot", "answer"), ("key", "a"), ("wait", 400), ("shot", "keyboard"), ("key", "up"), ("key", "up"), ("wait", 200), ("shot", "kb_suggest"), ("key", "a"), ("wait", 200), ("shot", "kb_accepted"),
          ("key", "down"), ("key", "down"), ("key", "a"), ("key", "right"), ("key", "a"), ("wait", 200), ("shot", "kb_typed"), ("key", "up"), ("key", "up"), ("key", "up"), ("wait", 200), ("shot", "kb_caret"),
          ("key", "up"), ("key", "right"), ("key", "right"), ("wait", 300), ("shot", "kb_special"), ("key", "a"), ("wait", 600), ("shot", "kb_phone"), ("key", "b"), ("key", "right"), ("key", "right"), ("key", "right"), ("key", "a"), ("wait", 5000), ("shot", "answer2"),
          ("key", "up"), ("key", "up"), ("wait", 400), ("shot", "scrolled_up"), ("key", "right"), ("wait", 90), ("shot", "menu_moving"), ("wait", 500), ("shot", "menu")] + [("key", "down")] * 5 + [("key", "a"), ("wait", 600), ("shot", "chats"), ("key", "b"), ("wait", 400), ("key", "right"), ("wait", 300)] + [("key", "down")] * 6 + [("key", "a"), ("wait", 600), ("shot", "picker")]
          + sum([[("key", "right"), ("wait", 700), ("shot", "bot%d" % k)] for k in range(1, 8)], [])
          + [("key", "down"), ("wait", 600), ("shot", "keys"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("wait", 400), ("shot", "keys_custom")]),
  ("music", [("file", "/music/Ode to Joy.rtttl", "Ode:d=4,o=5,b=140:" + ",".join(["e,e,f,g,g,f,e,d,c,c,d,e,e.,8d,2d", "e,e,f,g,g,f,e,d,c,c,d,e,d.,8c,2c"] * 4)), ("file", "/music/Короткий.rtttl", "x:d=8,o=5,b=180:c,e,g,c6"), ("file", "/music/Дуже довга назва моєї улюбленої пісні.rtttl", "x:d=8,o=5,b=180:c,e,g,c6")]
            + other("Music") + [("shot", "list"), ("key", "down"), ("wait", 400), ("shot", "disc"), ("key", "a"), ("wait", 2500), ("shot", "play"), ("key", "a"), ("wait", 1500), ("shot", "paused"), ("key", "a"), ("key", "up"), ("wait", 200), ("shot", "volume"), ("wait", 30000), ("shot", "later"), ("key", "right"), ("wait", 300), ("shot", "next"), ("wait", 2500), ("shot", "auto_next"), ("key", "b"), ("wait", 300), ("key", "up"), ("key", "a"), ("wait", 600), ("shot", "melodies"), ("key", "b")]),
  ("web", [("set", "wifi", 1), ("wait", 2200)] + other("Internet") + [("shot", "home"), ("key", "down"), ("key", "down"), ("key", "down"), ("wait", 300), ("shot", "home2")]
          + [("key", "up", 120)] * 3 + web("Wikipedia") + [("shot", "ask")] + [("key", "a"), ("key", "right"), ("key", "a"), ("wait", 200), ("set", "enter", 1)] + [("wait", 500), ("shot", "search"), ("wait", 1200), ("shot", "wiki"), ("key", "down"), ("key", "down"), ("wait", 500), ("shot", "wiki_end"), ("key", "b")]
          + web("Translate", "Wikipedia") + [("key", "a"), ("key", "right"), ("key", "a"), ("wait", 200), ("set", "enter", 1)] + [("wait", 1700), ("shot", "translate"), ("key", "right"), ("wait", 300), ("shot", "copied"), ("key", "b")]
          + web("Crypto", "Translate") + [("wait", 1200), ("shot", "crypto"), ("key", "up"), ("wait", 400), ("shot", "crypto_end"), ("key", "b")] + web("Space station", "Crypto") + [("wait", 1500), ("shot", "iss"), ("wait", 700), ("shot", "iss2"), ("wait", 60000), ("shot", "iss_later"), ("key", "b")]),
  ("modules", [] if os.environ.get("BOARD") == "wroom" else                       # модулі «під'єднує» EMU_MOD=mic,imu,nrf (або cc)
             [("file", "/ai/groq.key", "gsk_test"), ("set", "wifi", 1), ("wait", 2200)] + tool("Modules") + [("shot", "look"), ("wait", 1000), ("shot", "list"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "wiring"), ("key", "b"), ("wait", 300), ("key", "up"), ("key", "up"), ("key", "a"), ("wait", 400), ("shot", "wiring_mic"), ("key", "b"), ("key", "b")]
             + tool("Radio air") + [("wait", 3000), ("shot", "radio"), ("key", "right"), ("wait", 1200), ("shot", "radio2"), ("key", "b")] + tool("Level") + [("wait", 900), ("shot", "level"), ("key", "a"), ("wait", 300), ("shot", "level_zero"), ("key", "b")]
             + other("Notes") + [("key", "a"), ("wait", 700), ("shot", "kb"), ("key", "up"), ("key", "up"), ("key", "up"), ("hold", "a", 700), ("wait", 300), ("key", "up"), ("wait", 300), ("shot", "text_menu"), ("key", "a"), ("wait", 1500), ("shot", "voice"), ("key", "a"), ("wait", 600), ("shot", "voice_wait"), ("wait", 1500), ("shot", "voice_done")]),
  ("wires", [] if os.environ.get("BOARD") == "wroom" else sum([tool(t) + [("wait", 700), ("shot", n), ("key", "right"), ("wait", 400), ("shot", n + "_moved"), ("key", "down"), ("wait", 300), ("shot", n + "_next"), ("key", "b"), ("wait", 400)] for t, n in (("Level", "gyro"), ("Radio air", "radio"), ("NFC tags", "nfc"))], [])
             + [("set", "buz", 39)] + sum([tool(t) + [("wait", 700), ("shot", n + "_snd"), ("key", "left"), ("wait", 400), ("shot", n + "_snd2"), ("key", "b"), ("wait", 400)] for t, n in (("Level", "gyro"), ("Radio air", "radio"), ("Servo", "servo"))], [])
             + tool("Modules") + [("wait", 2500), ("shot", "list"), ("key", "up"), ("wait", 400), ("shot", "list_end"), ("key", "a"), ("wait", 600), ("shot", "disk"), ("key", "b"), ("wait", 400), ("key", "down"), ("key", "a"), ("wait", 600), ("shot", "mic"), ("key", "b"), ("key", "b")]
             + tool("IR learn") + [("wait", 500), ("shot", "ir"), ("key", "a"), ("wait", 600), ("shot", "ir_wire"), ("key", "b"), ("wait", 300), ("key", "b")]),
  ("limits", ([("file", "/ai/google.key", "AIza_test"), ("file", "/ai/groq.key", "gsk_test")] + [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("limit demo") + [("wait", 700), ("shot", "switch"), ("wait", 4500), ("shot", "answer"), ("wait", 600)]
             + [("key", "right"), ("wait", 400), ("shot", "menu"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "copied"), ("wait", 1500), ("key", "right"), ("wait", 300), ("key", "down"), ("key", "down"), ("wait", 300), ("shot", "menu2"), ("key", "a"), ("wait", 700), ("shot", "ask"), ("type", "Translate"), ("wait", 5500), ("shot", "asked"), ("key", "up"), ("key", "up"), ("key", "up"), ("key", "up"), ("wait", 500), ("shot", "asked_up")]
             + [("key", "right"), ("wait", 300), ("key", "up"), ("key", "up"), ("wait", 300), ("key", "a"), ("wait", 700), ("shot", "keys"), ("key", "down"), ("wait", 400), ("shot", "keys2")]
             + other("Notes") + [("key", "a"), ("wait", 700), ("key", "up"), ("key", "up"), ("key", "up"), ("hold", "a", 700), ("wait", 400), ("shot", "text"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "old"), ("key", "a"), ("wait", 500), ("shot", "pasted")]
             + other("Terminal") + [("key", "a"), ("wait", 300), ("type", "echo hey | clip"), ("wait", 300), ("key", "a"), ("wait", 300), ("type", "clip -l"), ("wait", 400), ("shot", "term")])),
  ("nettest", [("set", "wifi", 1), ("wait", 2200)] + web("Connection test") + [("shot", "t1"), ("wait", 900), ("shot", "t2"), ("wait", 2200), ("shot", "ok"), ("set", "neterr", -24), ("key", "a"), ("wait", 2400), ("shot", "fail"), ("key", "b"), ("wait", 300)]
             + [("key", "up", 120)] * 9 + [("key", "a"), ("wait", 1200), ("shot", "weather_old"), ("wait", 2500), ("shot", "weather_old2"), ("key", "b"), ("wait", 300)] + web("Crypto", "Weather") + [("wait", 1500), ("shot", "err"), ("key", "right"), ("wait", 2600), ("shot", "jump"), ("key", "b"), ("set", "neterr", 0)]),
  ("hidhost", other("Bluetooth") + [("key", "up"), ("wait", 300), ("key", "a"), ("wait", 300), ("shot", "tip1"), ("wait", 200), ("wait", 1200), ("shot", "list"), ("key", "down"), ("key", "down"), ("wait", 400), ("shot", "other"), ("key", "a"), ("wait", 1900), ("shot", "why"),
              ("wait", 2600), ("key", "down"), ("key", "down"), ("key", "down"), ("wait", 300), ("shot", "last"), ("key", "a"), ("wait", 600), ("shot", "wire"), ("key", "a"), ("wait", 400), ("shot", "ask"), ("key", "b"), ("key", "b")]),
  ("hidnone", [("env", "EMU_NOBLE", "1")] + other("Bluetooth") + [("key", "up"), ("wait", 300), ("key", "a"), ("wait", 1500)] + sum([[("shot", "n%d" % k), ("wait", 3500)] for k in range(4)], [])),
  ("mygames", H + [("key", "a"), ("wait", 300)] + [("key", "down", 150)] * (os.environ.get("BOARD") != "wroom") + [("shot", "row"), ("key", "a"), ("wait", 500), ("shot", "empty"), ("key", "a"), ("wait", 500), ("shot", "offline"), ("key", "b"), ("wait", 300), ("set", "wifi", 1), ("wait", 2500), ("key", "a"), ("wait", 300), ("shot", "loading"), ("wait", 1000), ("shot", "list"),
              ("key", "a"), ("wait", 300), ("shot", "get"), ("wait", 1000), ("shot", "got"), ("key", "a"), ("wait", 800), ("shot", "play"), ("hold", "b", 1500), ("wait", 600), ("shot", "mine"), ("hold", "a", 700), ("wait", 400), ("shot", "menu"), ("key", "up"), ("key", "up"), ("wait", 300), ("shot", "menu_end"), ("key", "a"), ("wait", 600), ("shot", "moved")]),
  ("luagames", [("file", "/games/" + os.path.basename(f), open(f, encoding="utf-8").read()) for f in sorted(__import__("glob").glob(os.path.join(_SRC, "../../games/*.vap")))]
              + H + [("key", "a"), ("wait", 300)] + [("key", "down", 150)] * (os.environ.get("BOARD") != "wroom") + [("key", "a"), ("wait", 700), ("shot", "list")]
              + sum([[("key", "a"), ("wait", 700), ("shot", "g%d" % k), ("key", "a"), ("wait", 1200), ("hold", "a", 300), ("hold", "right", 400), ("shot", "g%d_play" % k), ("wait", 300), ("hold", "a", 200), ("wait", 300), ("key", "a"), ("wait", 700), ("shot", "g%d_more" % k), ("wait", 9000), ("shot", "g%d_end" % k), ("key", "b"), ("wait", 500), ("key", "down"), ("wait", 300)] for k in range(7)], [])),
  ("recorder", tool("Recorder") + [("shot", "empty"), ("key", "a"), ("wait", 1500), ("shot", "recording"), ("key", "a"), ("wait", 400), ("shot", "saved"), ("wait", 1500), ("shot", "list")]),
  ("extras", other("Notes") + [("shot", "notes_empty"), ("key", "a"), ("wait", 300), ("key", "a"), ("key", "a"), ("key", "down"), ("key", "down"), ("key", "down"),
              *[("key", "right", 80)] * 5, ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "a"), ("wait", 600), ("shot", "notes_list"),
              ("key", "a"), ("wait", 500), ("shot", "note_open")]
            + other("QR codes") + [("wait", 700), ("shot", "qr_web"), ("key", "right"), ("wait", 700), ("shot", "qr_wifi"), ("key", "right"), ("key", "right"), ("wait", 700), ("shot", "qr_github")]
            + other("Dice") + [("shot", "dice"), ("key", "a"), ("wait", 300), ("shot", "dice_rolling"), ("wait", 900), ("shot", "dice_done"), ("key", "right"), ("key", "a"), ("wait", 200), ("shot", "coin_flip"), ("wait", 900), ("shot", "coin"), ("key", "right"), ("key", "a"), ("wait", 1000), ("shot", "number")]
            + other("Morse") + [("shot", "morse"), ("key", "right"), ("wait", 700), ("shot", "morse_play")]),
  ("terminal", other("Terminal") + [("wait", 600), ("shot", "first")]
             + sum([[("key", "a"), ("wait", 300), ("type", c), ("wait", 300), ("shot", n)] for c, n in (("ls -l /", "ls"), ("df", "df"), ("echo privit > /notes/a.txt", "echo"), ("cat /notes/a.txt | wc", "pipe"), ("ps", "ps"), ("cat /ai/groq.key", "denied"), ("nosuch", "unknown"))], [])
             + [("key", "a"), ("wait", 300), ("shot", "kb"), ("type", "sudo ls /logs"), ("wait", 300), ("shot", "sudo_ask"), ("key", "right"), ("key", "a"), ("wait", 500), ("shot", "sudo_done"), ("key", "right"), ("wait", 500), ("shot", "cmds"), ("key", "b"), ("wait", 300), ("key", "up"), ("key", "up"), ("wait", 300), ("shot", "scroll"),
                ("key", "a"), ("wait", 300), ("type", "cmatrix"), ("wait", 1500), ("shot", "matrix"), ("key", "b"), ("wait", 300), ("key", "a"), ("wait", 300), ("type", "sl"), ("wait", 1500), ("shot", "train")]),
  ("panel", H + [("shot", "menu"), ("key", "up"), ("wait", 500), ("key", "up"), ("wait", 400), ("shot", "bat_sel"), ("key", "a"), ("wait", 300), ("shot", "saving_toast"), ("wait", 2500), ("key", "a"), ("wait", 2800), ("hold", "a", 900), ("wait", 600), ("shot", "bat_screen"), ("key", "b"), ("wait", 600), ("shot", "back"), ("key", "down"), ("wait", 300)]
          + sum([[("key", "right"), ("wait", 400), ("shot", "p%d" % k)] for k in range(1, 6)], [])),
  ("hog", [("set", "load", 312)] + H + [("wait", 2900), ("shot", "in"), ("wait", 500), ("shot", "hog"), ("wait", 1500), ("shot", "hog2"), ("wait", 3500), ("shot", "after")] + other("Battery") + [("wait", 900), ("shot", "battery"), ("set", "load", 0), ("wait", 2500), ("shot", "battery_ok"), ("set", "charge", 1), ("wait", 2500), ("shot", "battery_chg"), ("set", "charge", 0)]),
  ("agent", [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + [("shot", "empty"), ("key", "a"), ("wait", 400), ("type", "make a game"), ("wait", 5000), ("shot", "testing"), ("wait", 5000), ("shot", "ask_install"), ("key", "right"), ("key", "a"), ("wait", 1500), ("shot", "game"), ("key", "b"), ("wait", 800), ("shot", "left")]
          + other("AI chat") + [("key", "a"), ("wait", 400), ("type", "disk please"), ("wait", 5000), ("shot", "cmd"), ("key", "right"), ("wait", 500), ("shot", "menu"), ("key", "b")]
          + [("file", "/apps/Bad.vap", "--[[ GameOS app\nname = Bad\n]]\nfunction draw() text(1, 20, nope.x) end\n")] + other("My apps") + [("wait", 600), ("shot", "apps"), ("key", "a"), ("wait", 900), ("shot", "err"), ("key", "right"), ("wait", 900), ("shot", "fix")]),
  ("nfc", tool("NFC tags") + [("wait", 200), ("shot", "no_module" if "nfc" not in os.environ.get("EMU_MOD", "") else "scan"), ("wait", 5600), ("shot", "empty_tag"), ("key", "a"), ("wait", 400), ("shot", "menu"), ("key", "a"), ("wait", 700), ("shot", "hold"), ("wait", 900), ("shot", "written"), ("wait", 2600), ("shot", "rick"), ("key", "a"), ("wait", 300), ("key", "up"), ("key", "up"), ("key", "up"), ("key", "a"), ("wait", 900), ("shot", "qr"), ("key", "b"), ("wait", 300)]
          + tool("Modules") + [("wait", 1800), ("key", "up"), ("wait", 400), ("shot", "list"), ("key", "a"), ("wait", 500), ("shot", "wiring")]),
  ("phrases", other("Bluetooth") + [("shot", "menu"), ("key", "a"), ("wait", 900), ("set", "ble", 1), ("key", "down"), ("wait", 300), ("shot", "cursor"), ("key", "down"), ("key", "down"), ("key", "down"), ("wait", 300), ("shot", "row"), ("key", "a"), ("wait", 700), ("shot", "phrases"), ("key", "down"), ("key", "a"), ("wait", 200), ("shot", "typed"), ("key", "right"), ("wait", 500), ("shot", "hot"), ("key", "a"), ("wait", 300), ("shot", "hot_sent")]),
  ("boot", sum([[("wait", 165), ("shot", "%.2f" % ((k + 1) * .165))] for k in range(33)], [])),
  ("apps", sum([[("file", "/apps/%s.vap" % n, open(os.path.join(_SRC, "../../apps/%s.vap" % n), encoding="utf-8").read())] for n in ("Hello", "Dodge", "Cube", "Sensors")], [])
           + other("My apps") + [("wait", 700), ("shot", "list")]
           + [("key", "a"), ("wait", 900), ("shot", "a1"), ("wait", 4500), ("shot", "a1b"), ("key", "b"), ("wait", 700)]
           + sum([[("key", "down"), ("wait", 300), ("key", "a"), ("wait", 900), ("shot", "a%d" % k), ("hold", "a" if k == 4 else "right", 300), ("wait", 3500), ("shot", "a%db" % k), ("key", "b"), ("wait", 700)] for k in (2, 3, 4)], [])),
  ("ailuas", [("file", "/apps/" + os.path.basename(f), open(f, encoding="utf-8").read()) for f in (sorted(__import__("glob").glob(os.environ["AI_APPS"] + "/*.vap")) if os.environ.get("AI_APPS") else [])]
           + other("My apps") + [("wait", 700), ("shot", "list")] + sum([[("key", "a"), ("wait", 900), ("shot", "%d" % k), ("hold", "left", 400), ("wait", 2500), ("shot", "%db" % k), ("hold", "b", 1300), ("wait", 700), ("key", "down"), ("wait", 300)] for k in range(4)], []) if os.environ.get("AI_APPS") else []),
  ("sudo", other("Terminal") + [("wait", 500)] + sum([[("key", "a"), ("wait", 300), ("type", c), ("wait", 400), ("shot", n)] for c, n in (("sudo passwd", "confirm"),)], [])
           + [("key", "right"), ("key", "a"), ("wait", 600), ("shot", "newpass"), ("type", "1234"), ("wait", 300), ("shot", "set"), ("key", "a"), ("wait", 300), ("type", "exit"), ("key", "a"), ("wait", 300), ("type", "sudo ls -a /ai"), ("wait", 300), ("shot", "ask"), ("type", "9999"), ("wait", 300), ("shot", "wrong"), ("key", "a"), ("wait", 300), ("type", "sudo ls -a /ai"), ("wait", 300), ("type", "1234"), ("wait", 300), ("shot", "ok")]),
  ("fps", H + [("key", "right"), ("key", "a"), ("wait", 500), ("key", "down"), ("key", "a"), ("wait", 400), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 1200), ("shot", "settings"), ("set", "home", 1), ("wait", 700), ("shot", "menu"), ("key", "up"), ("wait", 600), ("shot", "panel"), ("key", "b"), ("wait", 300), ("key", "down"), ("wait", 700), ("shot", "sheet"), ("key", "b"), ("wait", 300)]
           + sum([other(n) + [("wait", 900), ("shot", n.replace(" ", "_"))] for n in _names("launcher.cpp", "APPS") if n != "Tools"], [])
           + other("Notes") + [("key", "a"), ("wait", 700), ("shot", "keyboard"), ("key", "b"), ("wait", 400)]
           + other("Files") + [("hold", "a", 900), ("wait", 500), ("shot", "file_menu"), ("wait", 600), ("shot", "file_menu2"), ("key", "b"), ("wait", 300)] + other("Internet") + H + [("key", "right"), ("key", "a"), ("wait", 700), ("shot", "cats")] + sum([[("key", "down", 60), ("shot", "sc%d" % k), ("wait", 60)] for k in range(4)], []) + tool("Recorder") + [("shot", "rec")]
           + game(1) + [("key", "a"), ("wait", 900), ("shot", "snake")] + game(3) + [("key", "a"), ("wait", 1400), ("shot", "space")] + game(6) + [("wait", 900), ("shot", "flappy")] + game(2) + [("key", "a"), ("wait", 900), ("shot", "pong")]
           + tool("RGB LED") + [("shot", "rgb")] + tool("Servo") + [("key", "a"), ("wait", 500), ("shot", "servo")]),
  ("aiwait", [] if os.environ.get("BOARD") == "wroom" else [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("wait demo") + [("wait", 1500), ("shot", "w1"), ("wait", 9000), ("shot", "w2"), ("wait", 12000), ("shot", "done")]),
  ("battery2", H + [("key", "down", 60), ("wait", 60), ("shot", "sliding"), ("wait", 900), ("shot", "open"), ("key", "a", 60), ("shot", "eco_fill"), ("wait", 900), ("shot", "eco_on"), ("key", "right"), ("wait", 900), ("shot", "p1"),
              ("key", "right"), ("wait", 900), ("shot", "p2"), ("key", "right"), ("wait", 900), ("shot", "p3"), ("key", "right"), ("wait", 900), ("shot", "p4"), ("key", "up", 60), ("wait", 60), ("shot", "closing"), ("wait", 600), ("shot", "menu"),
              ("set", "charge", 1), ("wait", 250), ("shot", "ch0"), ("wait", 300), ("shot", "ch1"), ("wait", 900), ("shot", "ch2"), ("key", "down"), ("wait", 1500), ("shot", "charging"), ("set", "charge", 0)]),
  ("blocks", [] if os.environ.get("BOARD") == "wroom" else game(8) + [("shot", "title"), ("key", "a"), ("wait", 500), ("shot", "start")] + sum([[("key", k), ("wait", 120), ("key", "up"), ("wait", 200)] for k in ("left", "right", "a", "left", "right", "right", "a", "left", "right")], []) + [("shot", "play"), ("key", "a"), ("wait", 60), ("shot", "turn"), ("key", "b"), ("wait", 500), ("shot", "pause"), ("key", "a"), ("wait", 300)] + [("key", "up", 250)] * 16 + [("shot", "fill"), ("wait", 1500), ("shot", "over")]),
  ("g2048", [] if os.environ.get("BOARD") == "wroom" else game(9) + [("shot", "title"), ("key", "a"), ("wait", 500), ("shot", "start"), ("key", "left", 40), ("shot", "slide")] + sum([[("key", k, 60), ("wait", 260)] for k in ("up", "left", "down", "left") * 14], []) + [("shot", "play"), ("key", "a"), ("wait", 200), ("shot", "undo")] + sum([[("key", k, 60), ("wait", 200)] for k in ("up", "left", "down", "right") * 30], []) + [("shot", "late")]),
  ("aikey", other("AI chat") + [("key", "down"), ("key", "down"), ("wait", 400), ("shot", "idea"), ("key", "a"), ("wait", 900), ("shot", "how1"), ("key", "right"), ("wait", 900), ("shot", "how2"), ("key", "a"), ("wait", 600), ("shot", "type")] + ([] if os.environ.get("BOARD") == "wroom" else [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("think demo") + [("wait", 950), ("shot", "think"), ("wait", 2500), ("shot", "answer")])),
  ("toys", [] if os.environ.get("BOARD") == "wroom" else other("Toys") + [("shot", "list")] + sum([[("key", "a"), ("wait", 2500), ("shot", n), ("key", "a"), ("wait", 700), ("shot", n + "_a"), ("key", "b"), ("wait", 300), ("key", "down"), ("wait", 200)]
            for n in ("matrix", "fireworks", "donut", "aquarium", "ball", "cookie", "fire", "plasma", "life", "sketch")], [])),
  ("media", [] if os.environ.get("BOARD") == "wroom" else [("file", "/1 media/" + n, open(os.path.join(_MEDIA, n), "rb").read()) for n in sorted(os.listdir(_MEDIA))]
            + other("Files") + [("shot", "files"), ("key", "down"), ("key", "a"), ("wait", 600), ("shot", "list")]
            + sum([[("key", "a"), ("wait", 900), ("shot", n.split(".")[0]), ("wait", 700), ("shot", n.split(".")[0] + "2"), ("key", "b"), ("wait", 400), ("key", "down"), ("wait", 200)] for n in sorted(os.listdir(_MEDIA))], [])),
  ("aiedit", [] if os.environ.get("BOARD") == "wroom" else [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("catch game") + [("wait", 15000), ("shot", "install"), ("key", "right"), ("key", "a"), ("wait", 1500), ("shot", "game"), ("key", "b"), ("wait", 900)]
            + other("AI chat") + _ask("make it faster") + [("wait", 2000), ("shot", "editing"), ("wait", 8000), ("shot", "update"), ("key", "right"), ("key", "a"), ("wait", 1500), ("shot", "game2"), ("key", "b"), ("wait", 900)]
            + other("My apps") + [("hold", "a", 900), ("wait", 500), ("shot", "menu")] + [("key", "down")] * 7 + [("wait", 300), ("shot", "menu_end")]),
  # правка не лягла → програма цілком; відповідь обірвалась → дописане; асистент мовчить → відповідає інший
  ("aifix", [] if os.environ.get("BOARD") == "wroom" else [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("catch game") + [("wait", 15000), ("key", "right"), ("key", "a"), ("wait", 1200), ("key", "b"), ("wait", 900)] + other("AI chat")
             + _ask("wrong edit") + [("wait", 2300), ("shot", "rewriting"), ("wait", 6500), ("shot", "update"), ("key", "right"), ("key", "a"), ("wait", 1500), ("shot", "game2"), ("key", "b"), ("wait", 900)] + other("AI chat") + [("shot", "chat")]
             + _ask("half demo") + [("wait", 5500), ("shot", "rest"), ("wait", 6500), ("shot", "whole"), ("key", "b"), ("wait", 500)]),
  ("aisilent", [] if os.environ.get("BOARD") == "wroom" else [("file", "/ai/google.key", "k"), ("file", "/ai/groq.key", "k"), ("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("silent demo") + [("wait", 250), ("shot", "t1"), ("wait", 100), ("shot", "t2"), ("wait", 700), ("shot", "t3"), ("wait", 2500), ("shot", "t4"), ("wait", 1500), ("shot", "t5")]),
  ("aifiles", [] if os.environ.get("BOARD") == "wroom" else [("file", "/ai/groq.key", "k"), ("file", "/ai/google.key", "k"), ("file", "/notes/plan.txt", "Справи на вихідні\n1. Полагодити корпус\n2. Дописати гру\n3. Виспатись\n"), ("file", "/voice/memo.wav", "RIFF" + "x" * 3000), ("file", "/notes/very long name of a file.md", "# Title\ntext"), ("set", "wifi", 1), ("wait", 2200)]
              + other("AI chat") + [("key", "down"), ("key", "down"), ("key", "right"), ("wait", 300)] + [("key", "down")] * 3 + [("shot", "menu"), ("key", "a"), ("wait", 700), ("shot", "all"), ("key", "down"), ("wait", 300), ("shot", "all2"), ("key", "right"), ("wait", 400), ("shot", "tab1"), ("key", "right"), ("wait", 400), ("shot", "tab2"), ("key", "left"), ("key", "left"), ("wait", 300), ("shot", "tab0"),
                                    ("hold", "a", 700), ("wait", 300), ("key", "down"), ("hold", "a", 700), ("wait", 300), ("shot", "two"), ("key", "a"), ("wait", 500), ("shot", "ask"), ("type", "what is it"), ("wait", 900), ("shot", "sent"), ("wait", 5000), ("shot", "answer"), ("key", "up"), ("key", "up"), ("wait", 400), ("shot", "up")]),
  ("aidraw", [] if os.environ.get("BOARD") == "wroom" else [("set", "wifi", 1), ("wait", 2200)] + other("AI chat") + _ask("draw a cat") + [("wait", 3500), ("shot", "d1"), ("wait", 6000), ("shot", "d2"), ("wait", 3500), ("shot", "cat"), ("key", "b"), ("wait", 800), ("shot", "chat")]
            + _ask("melody please") + [("wait", 5500), ("shot", "m1"), ("wait", 3000), ("shot", "melody"), ("key", "b"), ("wait", 600)]),
  ("disks", [] if os.environ.get("BOARD") == "wroom" else [("file", "/int/note.txt", "hi")] + other("Files") + [("shot", "files"), ("key", "a"), ("wait", 500), ("shot", "int"), ("key", "b"), ("wait", 400), ("key", "left"), ("wait", 700), ("shot", "disks"),
             ("key", "down"), ("key", "down"), ("wait", 300), ("shot", "sd"), ("key", "a"), ("wait", 300), ("shot", "wires"), ("key", "b"), ("key", "b"), ("wait", 400)]),
  ("shop", [] if os.environ.get("BOARD") == "wroom" else game(0) + [("wait", 350), ("shot", "section"), ("wait", 1500), ("shot", "title"), ("wait", 2600), ("shot", "clean"), ("key", "right", 90), ("shot", "sliding"), ("wait", 500), ("shot", "next"), ("key", "up"), ("wait", 1600), ("shot", "mine_empty"), ("key", "down"), ("wait", 60), ("shot", "sec_move"), ("wait", 400), ("shot", "sec_name"),
             ("wait", 900), ("key", "a"), ("wait", 200), ("shot", "sheet"), ("wait", 1200), ("shot", "page"), ("key", "a"), ("wait", 500), ("shot", "no_wifi"), ("key", "b"), ("set", "wifi", 1), ("wait", 2500), ("key", "a"), ("wait", 900), ("key", "a"), ("wait", 250), ("shot", "loading"), ("wait", 2600), ("shot", "ready"),
             ("key", "b"), ("wait", 600), ("hold", "a", 750), ("wait", 500), ("shot", "menu"), ("key", "b"), ("wait", 300), ("key", "up"), ("wait", 1700), ("shot", "mine"), ("key", "up"), ("wait", 400), ("shot", "find_open"), ("wait", 1500), ("shot", "find"), ("key", "a"), ("wait", 500), ("type", "tet"), ("wait", 1800), ("shot", "found"),
             ("key", "b"), ("wait", 500), ("key", "right"), ("wait", 400), ("shot", "lucky_card"), ("key", "a"), ("wait", 500), ("shot", "spin"), ("wait", 2600), ("shot", "lucky"), ("key", "b"), ("wait", 500), ("key", "right"), ("wait", 300), ("key", "a"), ("wait", 1500), ("shot", "show"), ("key", "b"), ("wait", 500)]),
  ("shop_list", [] if os.environ.get("BOARD") == "wroom" else [("file", "/arduboy/My own game.hex", ":00000001FF"), ("file", "/arduboy/My own game.eep", "x"), ("file", "/arduboy/Sirene.hex", ":00000001FF"), ("file", "/arduboy/Super_Extra_Long_Arduboy_Game_Name_v1.2.3.hex", ":00000001FF")] + game(0) + [("wait", 1700), ("shot", "own_cover"), ("key", "right"), ("wait", 1500), ("shot", "known"),
             ("key", "right"), ("wait", 1500), ("shot", "long"), ("key", "left"), ("key", "left"), ("wait", 400), ("hold", "a", 750), ("wait", 400), ("shot", "menu"), ("key", "down"), ("wait", 200), ("key", "a"), ("wait", 500), ("shot", "delete"), ("key", "right"), ("wait", 200), ("key", "a"), ("wait", 900), ("shot", "deleted"),
             ("wait", 1500), ("key", "up"), ("wait", 400), ("key", "left"), ("wait", 400), ("shot", "view_card"), ("key", "a"), ("wait", 900), ("shot", "list_find"), ("key", "right"), ("wait", 900), ("shot", "list_mine"), ("key", "right"), ("wait", 900), ("shot", "list_arg"), ("key", "down"), ("key", "down"), ("wait", 400), ("key", "a"), ("wait", 500), ("shot", "list_page"), ("wait", 1600), ("shot", "list_sheet"), ("key", "b"), ("wait", 500), ("shot", "back")]),
  ("led_strip", tool("LED strip") + [("key", "down")] + [("key", "right", 120)] * 16 + [("wait", 900), ("shot", "test"), ("wait", 900), ("shot", "test2"), ("key", "down"), ("key", "down"), ("key", "right"), ("wait", 300), ("shot", "pin"), ("key", "down"), ("key", "right"), ("wait", 300), ("shot", "colors")]),
]
