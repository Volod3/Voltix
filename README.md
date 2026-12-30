<p align="center"><img src="docs/img/boot.png" width="512" alt="GameOS"></p>

<h1 align="center">Voltix · GameOS</h1>

<p align="center">
Саморобна портативна приставка на ESP32 з власною операційною системою.<br>
Ігри, мультиплеєр, Arduboy, чат зі ШІ, Wi-Fi, Bluetooth, ІЧ-пульт, диктофон — на екрані 128×64.
</p>

<p align="center">
<img src="docs/img/menu.png" width="256"> <img src="docs/img/top.png" width="256"> <img src="docs/img/games.png" width="256">
</p>

## Що вміє

| | |
|---|---|
| 🎮 **Ігри** | Snake, Pong (бот з 3 рівнями, 2 гравці, **онлайн**), Space Invaders, Arkanoid, Hopper, Flappy |
| 🕹️ **Arduboy** | емулятор ATmega32u4 — запускає сотні ігор Arduboy з файлів `.hex` |
| 📡 **Мультиплеєр** | дві приставки напряму через ESP-NOW, без роутера; простий API для своїх ігор |
| 🤖 **Чат зі ШІ** | Assistant без ключа, а також ChatGPT, Gemini, DeepSeek, Llama, Mistral, Qwen з безкоштовним ключем; підказки слів, введення з телефона, українська клавіатура |
| 🧰 **Програми** | нотатки, QR-коди, кубики/монетка, азбука Морзе, калькулятор, таймер, секундомір, ліхтарик |
| 📶 **Wi-Fi і веб-меню** | трансляція екрана, пульт, файли, конвертер, налаштування — у браузері |
| 🔵 **Bluetooth** | Air Mouse, медіапульт, клавіатура для ПК; **клавіатура й миша до приставки** |
| 📺 **ІЧ** | пульти у форматі Flipper Zero, навчання пульта, приймач, TV-B-Gone |
| 🎙️ **Диктофон** | запис з мікрофона MAX9814 у WAV |
| 🖼️ **Медіа** | фото й відео (конвертер з mp4), музика WAV/RTTTL, текст з кирилицею |
| ⚙️ **Система** | BIOS (← + → при старті), меню відновлення, журнал аварій, теми звуків, плавні анімації |

<p align="center">
<img src="docs/img/pong.png" width="256"> <img src="docs/img/ai.png" width="256"> <img src="docs/img/settings.png" width="256">
</p>
<p align="center">
<img src="docs/img/bios.png" width="256"> <img src="docs/img/arduboy.png" width="256"> <img src="docs/img/qr.png" width="256">
</p>

## Дві версії

| | **Voltix** | **Voltix NEO Ultra** |
|---|---|---|
| Плата | ESP32 WROOM, 4 МБ | ESP32-S3 Super Mini + Pro Micro + флеш 16 МБ |
| Прошити | `pio run -e esp32dev -t upload` | `pio run -t upload` |
| Розпіновка | [docs/PINOUT.md](docs/PINOUT.md) | [docs/ULTRA.md](docs/ULTRA.md) |
| Особливе | nRF24 | ігри Arduboy на справжньому чипі, датчик струму, 16 МБ під файли, 5 вільних пінів |

## Швидкий старт

```bash
git clone https://github.com/Volod3/Voltix && cd Voltix
pio run -e esp32dev -t upload                  # прошити приставку
python3 tools/emulator/emulator.py             # або грати на ПК: http://127.0.0.1:8765
python3 tools/convert.py відео.mp4 --fps 12    # конвертувати відео для приставки
```

**Повний посібник:** [docs/GUIDE.md](docs/GUIDE.md) — прошивка, BIOS, емулятор, конвертер, Arduboy,
ШІ, Bluetooth, мультиплеєр, як написати свою гру.

## Структура

```
src/vmain.cpp        ядро: головний цикл, старі інструменти, заставка
src/voltix.h         спільні оголошення;  src/config.h — піни і профілі плат
src/system/          екран, інтерфейс, звук, мережа, Bluetooth-хост, USB-хост, мультиплеєр, ШІ, BIOS
src/apps/            програми: меню, Wi-Fi, Bluetooth, ШІ, файли, налаштування, Arduboy, диктофон…
src/games/           ігри (кожна — окремий файл)
web/                 веб-меню (вбудовується в прошивку автоматично)
tools/emulator/      емулятор усієї прошивки на ПК + знімки екранів за сценаріями
tools/convert.py     конвертер картинок і відео; tools/converter.html — те саме в браузері
docs/                посібник, розпіновка, формати файлів
```

## Автор

Задумано, намальовано і зібрано **voltimeter**. Ігри Snake, Hopper і Flappy портовано з Arduboy
(MissSnake, Hopper by OBONO, FloatyBall). Бібліотеки: U8g2, NimBLE-Arduino, IRremoteESP8266,
ArduinoJson, Adafruit NeoPixel, RF24.

Ліцензія — [MIT](LICENSE); портовані ігри Arduboy — за ліцензіями їхніх авторів.
