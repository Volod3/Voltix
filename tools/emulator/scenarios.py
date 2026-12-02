# Сценарії для shoot.py: кожен починається з головного меню (("set","home",1)).
# Головне меню: Games(0) Settings(1) Other(2).
# Other: Tools(0) Internet(1) Files(2) Wi-Fi(3) Bluetooth(4) Calculator(5) Timer(6)
#        Stopwatch(7) Flashlight(8) Battery(9) About(10)
# Tools: IR remotes(0) IR learn(1) IR receiver(2) TV-B-Gone(3) RGB LED(4) LED strip(5)
#        Servo(6) GPIO(7) 2.4 GHz(8) Melodies(9) Button test(10)
H = [("set", "home", 1), ("wait", 400)]


def other(i):
    return H + [("key", "right"), ("key", "right"), ("key", "a"), ("wait", 300)] + [("key", "down", 120)] * i + [("key", "a"), ("wait", 500)]


def tool(i):
    return other(0) + [("key", "down", 120)] * i + [("key", "a"), ("wait", 700)]


def game(i):
    return H + [("key", "a"), ("wait", 300)] + [("key", "down", 150)] * i + [("key", "a"), ("wait", 1200)]


SCENARIOS = [
  ("menu", H + [("shot", "main"), ("key", "right"), ("wait", 300), ("shot", "settings"), ("key", "right"), ("wait", 300), ("shot", "other"),
                ("key", "up"), ("wait", 700), ("shot", "top"), ("key", "left"), ("wait", 400), ("shot", "top_bt")]),
  ("games", H + [("key", "a"), ("wait", 500), ("shot", "list")]
            + game(0) + [("shot", "snake"), ("key", "a"), ("wait", 900), ("shot", "snake_play")]
            + game(1) + [("shot", "pong"), ("key", "a"), ("wait", 900), ("shot", "pong_play")]
            + game(2) + [("shot", "space"), ("key", "a"), ("wait", 500), ("shot", "space_2"), ("key", "a"), ("wait", 900), ("shot", "space_play")]
            + game(3) + [("shot", "arkanoid"), ("key", "a"), ("wait", 900), ("shot", "arkanoid_play")]
            + game(4) + [("wait", 2500), ("shot", "hopper"), ("key", "a"), ("wait", 1500), ("shot", "hopper_play")]
            + game(5) + [("shot", "flappy"), ("key", "a"), ("wait", 700), ("shot", "flappy_play")]),
  ("apps", other(0) + [("shot", "tools")] + other(1) + [("shot", "internet")] + other(2) + [("shot", "files")]
           + other(3) + [("shot", "wifi")] + other(4) + [("shot", "bt")] + other(5) + [("shot", "calc")]
           + other(6) + [("shot", "timer")] + other(7) + [("shot", "stopwatch")] + other(8) + [("shot", "flash")]
           + other(9) + [("wait", 800), ("shot", "battery")] + other(10) + [("wait", 1200), ("shot", "about")]),
  ("tools", tool(0) + [("shot", "ir_remotes")] + tool(1) + [("shot", "ir_learn"), ("set", "ir", 1), ("wait", 300), ("shot", "ir_learn_got")]
            + tool(2) + [("set", "ir", 1), ("wait", 300), ("shot", "ir_rx")]
            + tool(3) + [("shot", "tvbgone"), ("key", "a"), ("wait", 600), ("shot", "tvbgone_run")]
            + tool(4) + [("shot", "rgb_led"), ("key", "down"), ("wait", 300), ("shot", "rgb_led_2")]
            + tool(5) + [("shot", "led_strip"), ("key", "a"), ("wait", 400), ("shot", "led_strip_2")]
            + tool(6) + [("shot", "servo"), ("key", "right"), ("wait", 300), ("shot", "servo_2")]
            + tool(7) + [("shot", "gpio"), ("key", "a"), ("wait", 300), ("shot", "gpio_2")]
            + tool(8) + [("wait", 1500), ("shot", "nrf")]
            + tool(9) + [("shot", "melodies"), ("key", "a"), ("wait", 500), ("shot", "melodies_play")]),
  ("bt", other(4) + [("shot", "menu"), ("key", "a"), ("wait", 300), ("shot", "bt_on"), ("key", "down"), ("key", "a"), ("wait", 600), ("shot", "mouse_waiting"), ("set", "ble", 1), ("wait", 400),
                     ("shot", "mouse"), ("hold", "right", 500), ("shot", "mouse_moving"), ("set", "home", 1), ("wait", 100)]
         + other(4) + [("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "media"), ("key", "a"), ("wait", 50), ("shot", "media_play")]
         + other(4) + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "keys")]
         + other(4) + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 800), ("shot", "scan")] + [("set", "ble", 0)]),
  ("wifi", other(3) + [("shot", "main"), ("key", "up"), ("wait", 300), ("shot", "focus_toggle"), ("key", "a"), ("wait", 500), ("shot", "ap_on"),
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
               + [("key", "down"), ("key", "a"), ("wait", 500), ("shot", "calibrate"), ("hold", "b", 900), ("wait", 300), ("key", "b"), ("wait", 400)]
               + [("key", "b"), ("wait", 300), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "system")]
               + [("hold", "b", 400), ("wait", 0), ("shot", "hold_sheet")]),
  ("about", other(10) + [("wait", 900), ("shot", "logo"), ("key","right"), ("wait", 1400), ("shot", "author")] + sum([[("key","right"),("wait",700),("shot","p%d"%k)] for k in range(2,7)], [])),
]
