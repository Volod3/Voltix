# Сценарії для shoot.py. Кожен починається з головного меню (після попереднього —
# повертаємось кнопкою B кілька разів).
HOME = [("key", "b"), ("key", "b"), ("key", "b"), ("key", "b"), ("wait", 600)]
SCENARIOS = [
  ("menu", [("wait", 300), ("shot", "main"), ("key", "right"), ("wait", 300), ("shot", "settings"), ("key", "right"), ("wait", 300), ("shot", "other"),
            ("key", "up"), ("wait", 120), ("shot", "top_opening"), ("wait", 600), ("shot", "top"), ("key", "left"), ("wait", 60), ("shot", "top_cursor_moving"),
            ("wait", 400), ("shot", "top_bt"), ("key", "down"), ("wait", 600), ("shot", "closed")] ),
  ("games", HOME + [("key", "a"), ("wait", 500), ("shot", "list"),
            ("key", "a"), ("wait", 1500), ("shot", "snake"), ("hold", "a", 100), ("hold", "b", 100), ("wait", 300), ("key", "b"), ("wait", 400),
            ("key", "down"), ("key", "a"), ("wait", 1000), ("shot", "pong"), ("key", "a"), ("wait", 800), ("shot", "pong_play")]),
]
