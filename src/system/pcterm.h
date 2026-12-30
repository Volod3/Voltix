// GameOS — ШІ в терміналі (команда ai) і термінал ПК
// ──────────────────────────────────────────────────────────────────────────────
//   ai чому гріється чип?          dmesg | ai поясни, що сталося
// ШІ відповідає просто в терміналі. Команди, що лише показують, приставка виконує одразу й повертає вивід ШІ;
// решту — після дозволу. Написану програму підхоплює екран чату: перевіряє, запускає і питає про встановлення.
#pragma once
#include <Arduino.h>

enum AtEvent : uint8_t { AT_IDLE, AT_WAIT, AT_TEXT, AT_ASK };       // AT_TEXT — є текст для екрана; AT_ASK — ШІ хоче виконати команду (вона в out)
bool aiTermStart(const char* question);     // false — ШІ зайнятий
AtEvent aiTermStep(String& out);            // кликати, доки не AT_IDLE
String aiTermAnswer(bool yes);              // відповідь на AT_ASK
void aiTermStop();
bool aiTermBusy();
String pcCommand(const char* line);         // запити tools/voltix.py: sh …, sh-pass, sh-prompt, ai-poll, ai-answer, ai-stop
