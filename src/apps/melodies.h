// GameOS — мелодії буззера (Tools → Melodies): звичайні рядки RTTTL. Регістр підібрано під п'єзо: нижче 400 Гц він майже німий.
// Народні й класичні — цілими фразами, решта — короткі впізнавані мотиви.
#pragma once
extern const char RICK_RTTTL[];                                  // його ж грає команда rickroll
struct BzM { const char* n; const char* rtttl; };
static const BzM melodies[] = {
  {"RICKROLL", RICK_RTTTL},
  {"TETRIS", "t:d=8,o=5,b=150:4e6,b,c6,4d6,c6,b,4a,a,c6,4e6,d6,c6,4b.,c6,4d6,4e6,4c6,4a,2a,p,4d6,f6,4a6,g6,f6,4e.6,c6,4e6,d6,c6,4b,b,c6,4d6,4e6,4c6,4a,2a,2e6,2c6,2d6,2b,2c6,2a,2g#,4b,4p,2e6,2c6,2d6,2b,4c6,4e6,2a6,1g#6"},
  {"MARIO", "m:d=16,o=5,b=100:e6,e6,p,e6,p,c6,8e6,8g6,8p,8g,8p,8c6,p,8g,p,8e,p,8a,8b,a#,8a,g.,32p,e6,g6,8a6,f6,8g6,8e6,c6,d6,8b,8p,8c6,p,8g,p,8e,p,8a,8b,a#,8a,g.,32p,e6,g6,8a6,f6,8g6,8e6,c6,d6,4b"},
  {"SHCHEDRYK", "s:d=8,o=6,b=160:4d,c,d,4a#5,4d,c,d,4a#5,4d,c,d,4a#5,4d,c,d,4a#5,4a#,a,a#,4g,4a#,a,a#,4g,4a#,a,a#,4g,4a#,a,a#,4g,4d7,c7,d7,4a#,4d7,c7,d7,4a#,4a#,a,a#,4g,4a#,a,a#,4g,4d,c,d,4a#5,4d,c,d,2g5"},
  {"NOKIA", "n:d=4,o=6,b=180:8e7,8d7,f#,g#,8c#7,8b,d,e,8b,8a,c#,e,2a,2p"},
  {"PAC-MAN", "p:d=16,o=6,b=112:b5,b,f#,d#,32b,f#.,8d#,c,c7,g,e,32c7,g.,8e,b5,b,f#,d#,32b,f#.,8d#,32d#,32e,f,32f,32f#,g,32g,32g#,a,4b,4p"},
  {"DOOM", "d:d=16,o=5,b=118:e,e,e6,e,e,d6,e,e,c6,e,e,a#,e,e,b,c6,e,e,e6,e,e,d6,e,e,c6,e,e,4a#.,e,e,e,e6,e,e,d6,e,e,c6,e,e,a#,e,e,b,c6,e,e,e6,e,e,d6,e,e,c6,e,e,4a#.,p"},
  {"BAD APPLE", "b:d=8,o=5,b=138:d#,f,f#,g#,4a#,d#6,c#6,4a#,4d#,a#,g#,f#,f,d#,f,f#,g#,4a#,g#,f#,f,d#,f,f#,f,d#,d,f,d#,f,f#,g#,4a#,d#6,c#6,4a#,4d#,a#,g#,f#,f,d#,f,f#,g#,4a#,g#,f#,4f,4f#,4g#,2a#"},
  {"MOUNTAIN KING", "k:d=8,o=5,b=168:b,c#6,d6,e6,f#6,d6,4f#6,f6,c#6,4f6,e6,c6,4e6,b,c#6,d6,e6,f#6,d6,f#6,b6,a6,f#6,d6,f#6,2a6,b,c#6,d6,e6,f#6,d6,4f#6,f6,c#6,4f6,e6,c6,4e6,b,c#6,d6,e6,f#6,d6,f#6,b6,a6,f#6,d6,f#6,2b6"},
  {"FUR ELISE", "f:d=8,o=5,b=150:e6,d#6,e6,d#6,e6,b,d6,c6,4a,p,c,e,a,4b,p,e,g#,b,4c6,p,e,e6,d#6,e6,d#6,e6,b,d6,c6,4a,p,c,e,a,4b,p,e,c6,b,2a.,p"},
  {"ODE TO JOY", "o:d=4,o=6,b=140:e,e,f,g,g,f,e,d,c,c,d,e,e.,8d,2d,e,e,f,g,g,f,e,d,c,c,d,e,d.,8c,2c"},
};
static const int MELODY_COUNT = sizeof melodies / sizeof melodies[0];
