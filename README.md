<p align="center"><img src="docs/img/boot.gif" width="512" alt="GameOS"></p>

<h1 align="center">Voltix · GameOS</h1>

<p align="center">
Саморобна кишенькова приставка на ESP32 з власною операційною системою.<br>
Ігри, мультиплеєр, справжній чип Arduboy, власні програми, ШІ, Wi-Fi, Bluetooth, ІЧ, музика — на екрані 128×64.
</p>

<p align="center">
<b>Українська</b> · <a href="README.en.md">English</a> · <a href="docs/GUIDE.md">Посібник</a> · <a href="docs/APPS.md">Написати свою програму</a>
</p>

<p align="center"><img src="docs/img/tour.gif" width="384" alt="Меню, про систему, космічна станція"> <img src="docs/img/games.gif" width="384" alt="Snake, Invaders, Arkanoid, Tanks"></p>

## Що вміє

| | |
|---|---|
| 🎮 **Ігри** | Snake (6 режимів), Pong, Invaders з босами, Arkanoid на 20 рівнів, Flappy, Tanks. З гіроскопом — ще **Marble**. Швидкість однакова за будь-якого FPS |
| 🧊 **3D-ігри** | **Bunker** — шутер у дусі DOOM; **Parkour** — шість рівнів по дахах, потягу й бабусиній кухні; **Fishing** — риболовля з магазином, снастями, що зношуються, і 13 видами риби; **Shahed** — комічна аркада: збивай дрони з пікапа або веди перехоплений назад відправнику. На Ultra вони вбудовані, на світлу качаються з інтернету. У всіх є гра вдвох |
| 📡 **Удвох** | Snake, Pong, Flappy, Tanks, Bunker, Parkour, Fishing і Shahed між двома приставками напряму (ESP-NOW), без роутера. Світла й Ultra грають разом |
| 🕹️ **Arduboy** | понад 300 ігор прямо з інтернету, з обкладинками й описами; окремий розділ TEAM a.r.g.; на справжньому ATmega32U4 з паузою: можна вийти й продовжити з того самого місця |
| 💬 **Друзі** | дві приставки пишуть одна одній повідомлення й обмінюються іграми та файлами без інтернету |
| 🎲 **My games** | Hopper, Blocks, 2048, гонка, сапер, посадка на Місяць та інші — качаються прямо на приставку, а доти не займають у ній місця; свою гру з обкладинкою й описом можна написати [із шаблону](games/template.vap), закинути з телефона й надіслати другові |
| 🧩 **Власні програми** | один файл `.vap` на Lua: назва, іконка, дозволи, код. Пиши просто в браузері телефона й запускай по Wi-Fi |
| 🤖 **ШІ** | чат без ключа (безкоштовні моделі; їхні власники можуть зберігати запитання), читає файли й документи, а також Gemini, GPT-OSS, GLM, Mistral, Qwen з безкоштовним ключем і ChatGPT, Claude, DeepSeek з платним. На Ultra помічник сам пише програму, перевіряє й запускає її, виправляє помилки й лише тоді пропонує встановити; змінює готові програми, малює картинки, складає мелодії, розуміє знімки екрана й фото, виконує команди — з твого дозволу |
| 🌍 **Інтернет** | погода, курси НБУ, Вікіпедія, перекладач, крипта, політ МКС наживо |
| 🎵 **Музика** | програвач WAV і мелодій для буззера, що грає й під заставкою |
| 🎧 **Навушники** | увесь звук приставки — у телефон або ПК через веб-меню, а звідти в будь-які Bluetooth-навушники |
| 🖼️ **Файли** | GIF, PNG, JPG, MIDI, WAV, HTML, текст, відео — відкриваються просто на приставці (Ultra) |
| 🍩 **Іграшки** | матриця, салют, 3D-пончик, акваріум, вогонь, печиво з побажанням та інші (Ultra) |
| 📺 **ІЧ** | пульти у форматі Flipper Zero, навчання, приймач, TV-B-Gone |
| 🔵 **Bluetooth і USB** | приставка як миша, медіапульт, клавіатура і готові фрази одним натисканням; клавіатура й миша до приставки |
| 🔌 **Модулі** | мікрофон (диктування, диктофон), гіроскоп (миша нахилом, рівень), nRF24 і CC1101 (спектр), PN532 (записати посилання на NFC-мітку) |
| 📶 **Веб-меню** | живий плавний екран, пульт, звук, файли, конвертер відео й фото, редактор своїх ігор і програм, усі налаштування |
| 💻 **Термінал** | понад 50 команд, як у Linux, з `sudo` і ШІ (`dmesg \| ai поясни`) — на самій приставці й з ПК кабелем: `python3 tools/voltix.py` |
| ⚙️ **Система** | BIOS, меню відновлення, журнал аварій, економія енергії, теми звуків, плавні анімації |

<p align="center">
<img src="docs/img/terminal.gif" width="256" alt="Термінал"> <img src="docs/img/cube.gif" width="256" alt="Приклад програми"> <img src="docs/img/nfc.png" width="256" alt="NFC-мітка">
</p>
<p align="center">
<img src="docs/img/ai.png" width="256"> <img src="docs/img/iss.png" width="256"> <img src="docs/img/modules.png" width="256">
</p>
<p align="center">
<img src="docs/img/arkanoid.png" width="256"> <img src="docs/img/tanks.png" width="256"> <img src="docs/img/bios.png" width="256">
</p>

<p align="center"><img src="docs/img/aiapp.gif" width="384" alt="ШІ пише програму, приставка перевіряє її"> <img src="docs/img/battery.gif" width="384" alt="З головного меню вниз — до батареї з економією"></p>
<p align="center"><img src="docs/img/toys.gif" width="384" alt="Іграшки"> <img src="docs/img/aidraw.gif" width="384" alt="ШІ малює кота і складає мелодію"></p>
<p align="center"><img src="docs/img/mygames.gif" width="384" alt="Ігри з My games"> <img src="docs/img/savers.gif" width="384" alt="Заставки: акваріум, місто, тунель, вогнище"></p>
<p align="center"><img src="docs/img/library.gif" width="384" alt="Бібліотека ігор Arduboy"> <img src="docs/img/about.gif" width="384" alt="Про систему"></p>
<p align="center"><img src="docs/img/preview.png" width="776" alt="Емулятор у браузері"></p>
<p align="center"><sub>Знімки зроблено в емуляторі; відповіді ШІ на анімаціях — підготовлені приклади.</sub></p>

## Дві версії

| | **Voltix** | **Voltix NEO Ultra** |
|---|---|---|
| Плата | ESP32 WROOM, 4 МБ | ESP32-S3 Super Mini + Pro Micro + флеш 16 МБ |
| Прошити | `pio run -e esp32dev -t upload` | `pio run -t upload` |
| Розпіновка | [docs/PINOUT.md](docs/PINOUT.md) | [docs/ULTRA.md](docs/ULTRA.md) |
| Особливе | nRF24 | справжній чип Arduboy, датчик струму, 16 МБ під файли, 5 вільних пінів для модулів |
| Чого немає | ігор Arduboy, диктування, USB-миші | |

## Швидкий старт

```bash
git clone https://github.com/Volod3/Voltix && cd Voltix
pio run -t upload                       # прошити Ultra  (стара плата: -e esp32dev)
python3 tools/emulator/emulator.py      # або спробувати на ПК без приставки: http://127.0.0.1:8765
python3 tools/voltix.py                 # термінал приставки на ПК (кабель USB); --emu — без приставки
```

Далі ввімкни на приставці **Other → Wi-Fi → WEB MENU** і відкрий `gameos.local`: звідти закидають ігри, музику,
відео й програми.

## Своя програма за хвилину

```lua
--[[ GameOS app
name = Hello
]]
local x = 60
function update(dt)
  if key("left")  then x = x - 60 * dt end
  if key("right") then x = x + 60 * dt end
end
function draw()
  header("Hello")
  box(x, 40, 8, 8)
end
```

Збережи як `hello.vap`, закинь через веб-меню → **Додатки**, і вона з'явиться в **Other → My apps**.
Усі функції, дозволи й приклади: [docs/APPS.md](docs/APPS.md).

## Структура

```
src/vmain.cpp        ядро: головний цикл, заставка
src/system/          екран, інтерфейс, звук, мережа, Bluetooth, USB, Pro Micro, живлення, BIOS
src/apps/            програми: меню, Wi-Fi, ШІ, файли, музика, модулі, Lua…
src/games/           ігри на спільному рушії engine.h
lib/lua/             Lua 5.4 для власних програм
apps/                приклади програм .vap
web/                 веб-меню (вбудовується в прошивку автоматично)
tools/emulator/      емулятор усієї прошивки на ПК, знімки екранів, перевірка випадковими кнопками
tools/vap.py         обкладинка, опис і перевірка своєї гри .vap
tools/avrkernel/     маленьке ядро для Pro Micro: пауза і сон ігор
docs/                посібник, розпіновка, формати файлів
```

## Автор і подяки

Задумано, намальовано і зібрано **voltimeter**. Hopper портовано з гри OBONO для Arduboy, титульний малюнок Snake —
з MissSnake. Бібліотеки: U8g2, NimBLE-Arduino, IRremoteESP8266, ArduinoJson, Adafruit NeoPixel, RF24, QRCode, Lua.
Дані: Open-Meteo, НБУ, Вікіпедія, MyMemory, CoinGecko, Where the ISS at?, Natural Earth, FrequencyWords (CC BY-SA 4.0). Каталог ігор — ArduboyCollection і TEAM a.r.g.; ШІ без ключа — моделі через Kilo та Pollinations.

Ліцензія — [MIT](LICENSE); портовані ігри Arduboy — за ліцензіями їхніх авторів.
