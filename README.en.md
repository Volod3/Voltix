<p align="center"><img src="docs/img/boot.gif" width="512" alt="GameOS"></p>

<h1 align="center">Voltix · GameOS</h1>

<p align="center">
A home-built ESP32 handheld with its own operating system.<br>
Games, multiplayer, a real Arduboy chip, your own apps, AI chat, Wi-Fi, Bluetooth, infrared and music on a 128×64 screen.
</p>

<p align="center"><a href="README.md">Українська</a> · <b>English</b></p>

<p align="center"><img src="docs/img/tour.gif" width="384" alt="Menu, About, space station"> <img src="docs/img/games.gif" width="384" alt="Snake, Invaders, Arkanoid, Tanks"></p>
<p align="center"><img src="docs/img/library.gif" width="384" alt="Arduboy game library"> <img src="docs/img/about.gif" width="384" alt="About pages"></p>

- **Games:** Snake (6 modes), Pong, Invaders with bosses, a 20-level Arkanoid, Flappy and Tanks. With a gyroscope there is also **Marble**. Speed is the same at any frame rate.
- **3D games:** **Bunker**, a DOOM-style shooter; **Parkour**, six levels over roofs, a night train and a giant kitchen; **Fishing**, with a shop, gear that wears out and 13 kinds of fish; and **Shahed**, a comic arcade game: shoot drones down from a pickup truck or fly a hacked one back to its sender. They are built into the Ultra and downloaded to the light console. All of them can be played by two.
- **Two consoles:** Snake, Pong, Flappy and Tanks over ESP-NOW, no router needed.
- **Arduboy (Ultra):** 300+ free games with covers and descriptions, downloaded on the console, with a separate TEAM a.r.g. section. They run on a real ATmega32U4 and can be paused, left and resumed.
- **Friends:** two consoles send each other messages, games and files without the internet.
- **My games:** a racer, a minesweeper, a moon lander and more, downloaded straight to the console. Write your own from the [template](games/template.vap), with a cover, an icon and a description, and send it to a friend.
- **Your own apps:** one `.vap` file in Lua with a name, icon and permissions. Write it in the phone's browser and run it over Wi-Fi.
- **Terminal:** 50+ Linux-like commands with pipes and `sudo`, on the console itself and over USB.
- **AI chat:** on Ultra it can also write an app for the console and run commands, after you confirm.
- **Internet:** weather, Wikipedia, translator, crypto, live ISS map.
- **Modules, if attached:** microphone (dictation, recorder), gyroscope (tilt mouse, level), nRF24 and CC1101 (receive-only spectrum), PN532 (put a link on your own NFC tag).
- **Files (Ultra):** GIF, PNG, JPG, MIDI, WAV, HTML, text and video open right on the console.
- **Toys (Ultra):** Matrix rain, fireworks, a 3D donut, an aquarium, fire, fortune cookies and more.
- **Headphones:** the web menu plays everything the console plays, so any Bluetooth headphones work through your phone.
- **From a PC:** web menu with a smooth live screen, USB terminal, media converter, and a full emulator of the firmware.
- **AI (Ultra):** it writes an app, the console runs it, sends errors and screenshots back until it works, and only then asks to install it. It edits existing apps, draws pictures, writes buzzer tunes, reads your screenshots and photos, and answers in the terminal: `dmesg | ai explain`. It reads documents and code you attach. Works without a key (free models, whose owners may keep your questions); Gemini (free key) or Claude (paid key) write much better code.

## Quick start

```bash
git clone https://github.com/Volod3/Voltix && cd Voltix
pio run -t upload                       # Voltix NEO Ultra (ESP32-S3); old ESP32 WROOM board: -e esp32dev
python3 tools/emulator/emulator.py      # or try it on a PC: http://127.0.0.1:8765
python3 tools/voltix.py                 # the console's shell on your PC over USB (--emu: no console needed)
```

The detailed docs are in Ukrainian: [guide](docs/GUIDE.md), [writing apps](docs/APPS.md), [Ultra pinout](docs/ULTRA.md), [WROOM pinout](docs/PINOUT.md).

Designed, drawn and built by **voltimeter**. MIT licence; ported Arduboy games keep their authors' licences.
