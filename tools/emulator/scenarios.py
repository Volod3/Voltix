# Сценарії для shoot.py: кожен починається з головного меню (("set","home",1)).
# Головне меню: Games(0) Settings(1) Other(2).
# Other: Tools(0) AI chat(1) Internet(2) Files(3) Wi-Fi(4) Bluetooth(5) Calculator(6) Timer(7)
#        Stopwatch(8) Dictaphone(9) Notes(10) QR(11) Dice(12) Morse(13) Flashlight(14) Battery(15) About(16)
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
            + game(1) + [("shot", "snake"), ("key", "a"), ("wait", 900), ("shot", "snake_play")]
            + game(2) + [("shot", "pong"), ("key", "a"), ("wait", 900), ("shot", "pong_play"), ("hold", "up", 400), ("wait", 3000), ("shot", "pong_rally"), ("key", "b"), ("wait", 300), ("shot", "pong_pause"), ("key", "b"), ("wait", 100)]
            + game(2) + [("key", "down"), ("key", "down"), ("key", "a"), ("wait", 300), ("shot", "online_lobby"), ("key", "a"), ("wait", 400), ("shot", "online_wait"), ("wait", 1500), ("shot", "online_play")]
            + game(3) + [("shot", "space"), ("key", "a"), ("wait", 500), ("shot", "space_2"), ("key", "a"), ("wait", 900), ("shot", "space_play")]
            + game(4) + [("shot", "arkanoid"), ("key", "a"), ("wait", 900), ("shot", "arkanoid_play")]
            + game(5) + [("wait", 2500), ("shot", "hopper"), ("key", "a"), ("wait", 1500), ("shot", "hopper_play")]
            + game(6) + [("shot", "flappy"), ("key", "a"), ("wait", 700), ("shot", "flappy_play")]),
  ("apps", other(0) + [("shot", "tools")] + other(2) + [("shot", "internet")] + other(3) + [("shot", "files")]
           + other(4) + [("shot", "wifi")] + other(5) + [("shot", "bt")] + other(6) + [("shot", "calc")]
           + other(7) + [("shot", "timer")] + other(8) + [("shot", "stopwatch")] + other(14) + [("shot", "flash")]
           + other(15) + [("wait", 800), ("shot", "battery")] + other(16) + [("wait", 1200), ("shot", "about")]),
  ("tools", tool(0) + [("shot", "ir_remotes")] + tool(1) + [("shot", "ir_learn"), ("set", "ir", 1), ("wait", 300), ("shot", "ir_learn_got")]
            + tool(2) + [("set", "ir", 1), ("wait", 300), ("shot", "ir_rx")]
            + tool(3) + [("shot", "tvbgone"), ("key", "a"), ("wait", 600), ("shot", "tvbgone_run")]
            + tool(4) + [("shot", "rgb_led"), ("key", "down"), ("wait", 300), ("shot", "rgb_led_2")]
            + tool(5) + [("shot", "led_strip"), ("key", "a"), ("wait", 400), ("shot", "led_strip_2")]
            + tool(6) + [("shot", "servo"), ("key", "right"), ("wait", 300), ("shot", "servo_2")]
            + tool(7) + [("shot", "gpio"), ("key", "a"), ("wait", 300), ("shot", "gpio_2")]
            + tool(8) + [("wait", 1500), ("shot", "nrf")]
            + tool(9) + [("shot", "melodies"), ("key", "a"), ("wait", 500), ("shot", "melodies_play")]),
  ("bt", other(5) + [("shot", "menu"), ("key", "a"), ("wait", 300), ("shot", "bt_on"), ("key", "down"), ("key", "a"), ("wait", 600), ("shot", "mouse_waiting"), ("set", "ble", 1), ("wait", 400),
                     ("shot", "mouse"), ("hold", "right", 500), ("shot", "mouse_moving"), ("set", "home", 1), ("wait", 100)]
         + other(5) + [("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "media"), ("key", "a"), ("wait", 50), ("shot", "media_play")]
         + other(5) + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 500), ("shot", "keys")]
         + other(5) + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 800), ("shot", "scan")] + [("set", "ble", 0)]
         + other(5) + [("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "a"), ("wait", 1200), ("shot", "host_list"), ("key", "a"), ("wait", 400), ("shot", "host_connected"), ("hold", "b", 1200), ("wait", 300)]),
  ("wifi", other(4) + [("shot", "main"), ("key", "up"), ("wait", 300), ("shot", "focus_toggle"), ("key", "a"), ("wait", 500), ("shot", "ap_on"),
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
  ("about", other(16) + [("wait", 900), ("shot", "logo"), ("key","right"), ("wait", 1400), ("shot", "author")] + sum([[("key","right"),("wait",700),("shot","p%d"%k)] for k in range(2,7)], [])),
  ("ai", other(1) + [("shot", "empty"), ("key", "a"), ("wait", 300), ("shot", "keyboard"),
          ("key", "down"), ("key", "down"), ("key", "down"), ("key", "right"), ("key", "right"), ("key", "a"), ("wait", 200), ("shot", "kb_ua"),
          ("key", "up"), ("key", "up"), ("key", "a"), ("key", "right"), ("key", "a"), ("key", "right"), ("key", "a"), ("wait", 200), ("shot", "typed_ua"),
          ("key", "up"), ("key", "up"), ("key", "up"), ("key", "right"), ("key", "right"), ("key", "right"), ("key", "right"), ("key", "a"), ("wait", 150), ("shot", "sent"), ("wait", 300), ("shot", "thinking"), ("wait", 1500), ("shot", "answer"),
          ("key", "a"), ("wait", 300), ("key", "a"), ("key", "a"), ("key", "a"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "a"), ("wait", 1800), ("shot", "second_answer"),
          ("key", "up"), ("key", "up"), ("key", "up"), ("wait", 400), ("shot", "scrolled_up"),
          ("key", "right"), ("wait", 500), ("shot", "picker"), ("key", "right"), ("wait", 150), ("shot", "picker_moving"), ("wait", 400), ("shot", "picker_gemini"),
          ("key", "down"), ("wait", 500), ("shot", "keys"), ("key", "down"), ("key", "down"), ("key", "down"), ("key", "down"), ("wait", 400), ("shot", "keys_custom")]),
  ("recorder", other(9) + [("shot", "empty"), ("key", "a"), ("wait", 1500), ("shot", "recording"), ("key", "a"), ("wait", 400), ("shot", "saved"), ("wait", 1500), ("shot", "list")]),
  ("extras", other(10) + [("shot", "notes_empty"), ("key", "a"), ("wait", 300), ("key", "a"), ("key", "a"), ("key", "down"), ("key", "down"), ("key", "down"),
              ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "right", 80), ("key", "a"), ("wait", 600), ("shot", "notes_list"),
              ("key", "a"), ("wait", 500), ("shot", "note_open")]
            + other(11) + [("wait", 700), ("shot", "qr_web"), ("key", "right"), ("wait", 700), ("shot", "qr_wifi"), ("key", "right"), ("key", "right"), ("wait", 700), ("shot", "qr_github")]
            + other(12) + [("shot", "dice"), ("key", "a"), ("wait", 300), ("shot", "dice_rolling"), ("wait", 900), ("shot", "dice_done"), ("key", "right"), ("key", "a"), ("wait", 200), ("shot", "coin_flip"), ("wait", 900), ("shot", "coin"), ("key", "right"), ("key", "a"), ("wait", 1000), ("shot", "number")]
            + other(13) + [("shot", "morse"), ("key", "right"), ("wait", 700), ("shot", "morse_play")]),
]
