# Voltix — портативна консоль на ESP32 з GameOS

Дисплей 128×64, шість кнопок, RGB-світлодіод, буззер і AUX, ІЧ, Wi-Fi, Bluetooth.

| Збірка | Плата | Команда |
|---|---|---|
| **GameOS** | ESP32 WROOM 4 МБ | `pio run -e esp32dev -t upload` |
| **GameOS Ultra** | ESP32-S3 16 МБ | `pio run -e ultra -t upload` |
| **Емулятор** | ПК (браузер) | `python3 tools/emulator/emulator.py` → http://127.0.0.1:8090 |

Розпіновка: [docs/PINOUT.md](docs/PINOUT.md) (WROOM), [docs/ULTRA.md](docs/ULTRA.md) (S3).
Формати файлів і конвертер: [docs/FORMATS.md](docs/FORMATS.md), `tools/converter.html`.

## Що всередині

- **Меню** — карусель Games / Settings / Other; ↑ — верхнє меню (інверсія, ліхтарик, LED, Bluetooth, Wi-Fi).
- **Ігри** — Snake, Pong, Space Invaders, Arkanoid, Hopper, Flappy (кожна у `src/games/`).
- **Wi-Fi** — сканування, підключення з паролем (екранна клавіатура), точка доступу, веб-меню.
- **Веб-меню** — http://IP або http://gameos.local: трансляція екрана і пульт, файли, конвертер, Wi-Fi, ІЧ-пульт, звук, LED, налаштування.
- **Internet** — погода (Open-Meteo), курси НБУ, мій IP, ping, годинник (NTP).
- **Bluetooth** — ESP-MOUSE: миша (Air Mouse, з MPU6050 — нахилом), медіапульт, клавіатура з набором тексту, сканер BLE.
- **Tools** — ІЧ-пульти у форматі Flipper Zero, навчання пульта, приймач, TV-B-Gone, LED, стрічка, серво, GPIO, 2.4 ГГц, мелодії.
- **Файли** — фото (BMP/VXI), відео (VXV), музика (WAV на AUX, RTTTL), текст із кирилицею.
- **Програми** — калькулятор, таймер (сигнал миготить екраном), секундомір з колами, ліхтарик, акумулятор, «Про систему».
- **Звук** — фоновий, без затримок: буззер, AUX (PDM на одному піні) або обидва; теми звуків `.thm`.
- **Меню відновлення** — утримати B при увімкненні.

## Структура

```
src/vmain.cpp        ядро: налаштування, LED, старі інструменти, головний цикл
src/voltix.h         спільні оголошення;  src/config.h — піни і профілі плат
src/system/          дисплей, UI, звук, мережа, інтернет, ІЧ, веб, налаштування, запуск
src/apps/            екрани: меню, Wi-Fi, Bluetooth, файли, налаштування, програми, інструменти
src/games/           ігри
web/                 веб-меню (збирається в src/system/web_page.h автоматично)
tools/emulator/      емулятор: уся прошивка для ПК; shoot.py — знімки за сценаріями
tools/uisim/         швидкий стенд окремих екранів
```
