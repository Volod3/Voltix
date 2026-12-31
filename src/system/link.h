// Voltix — друзі поруч: повідомлення й файли між приставками без інтернету (ESP-NOW)
// ──────────────────────────────────────────────────────────────────────────────
// Дві приставки бачать одна одну, коли на обох відкрито Friends; після знайомства досить, щоб на другій був увімкнений Wi-Fi.
// Кожне повідомлення підтверджується й повторюється, файл іде шматками по 228 байтів вікном у 16 штук із контрольною сумою.
// Приймає лише від друзів і лише після «Так». Зв'язок не шифрується: паролів так не надсилайте.
#pragma once
#include <Arduino.h>

struct LinkPeer { uint8_t mac[6]; char name[17]; uint8_t ultra; bool friendly, asks; uint8_t unread; uint32_t seen; uint8_t last[6], lastN; };      // asks — просить дружити
struct LinkMsg { char t; uint8_t seq; uint32_t at; char s[181]; };      // t: '>' надіслано, '<' прийшло, '~' ще йде, '!' не дійшло; at — час (епоха) або 0
enum LinkSt : uint8_t { LX_NONE, LX_ASKING, LX_OFFER, LX_SEND, LX_TAKE, LX_DONE, LX_FAIL };      // чекаємо згоди · нам пропонують · віддаємо · беремо · готово · зірвалось
struct LinkXfer { LinkSt st; bool out; uint8_t mac[6]; char name[65], path[160], why[36]; uint32_t size, done, t0, t1; };
extern LinkXfer linkX;

void linkLoop();                                   // у systemLoop()
void linkApp(bool open);                           // екран Friends відкрито: шукаємо й показуємось
int linkCount(); LinkPeer* linkPeer(int i); LinkPeer* linkFind(const uint8_t* mac); bool linkOnline(const LinkPeer& p);
int linkUnread(); extern uint8_t linkFrom[6];      // linkFrom — хто озвався останнім: його розмову й відкриває сповіщення
void linkBefriend(LinkPeer& p); void linkReply(LinkPeer& p, bool yes); void linkForget(LinkPeer& p);
void linkChat(LinkPeer* p);                        // яку розмову відкрито (nullptr — жодної)
int linkMsgs(); const LinkMsg& linkMsg(int i); extern uint32_t linkGen;      // linkGen зростає, коли в розмові щось змінилось
bool linkSay(LinkPeer& p, const char* s); void linkClear(LinkPeer& p);
const char* linkOffer(LinkPeer& p, const char* path);      // nullptr — запропоновано, інакше причина
void linkAnswer(bool yes); void linkCancel();
const char* linkName(); void linkRename(const char* s);
bool linkWaving(); extern uint32_t linkWaveT; extern char linkWaveWho[17];      // хтось помахав
