; GameOS — маленьке ядро для Pro Micro (ATmega32U4): пауза і сон ігор Arduboy
; Дописується в кінець флеша кожної гри (0x7F00). ESP32 підміняє два вектори гри: RESET → k_reset, INT0 → k_int0.
; Пін D3 (PD0 = INT0): LOW — пауза або сон, відпущено — гра йде. Під час паузи чип у Power-down: усі таймери стоять,
; пам'ять гри ціла, тому вона продовжується з того самого місця. Власної пам'яті ядро не має — лише стек.
#define PIND   0x09
#define PORTD  0x0B
#define EIFR   0x1C
#define EIMSK  0x1D
#define PLLCSR 0x29
#define SMCR   0x33
#define MCUSR  0x34
#define SREG   0x3F
#define WDTCSR 0x60
#define EICRA  0x69
#define ADCSRA 0x7A
#define USBCON 0xD8
.section .text
.global k_reset
k_reset:                        ; одразу після RESET: переривання вимкнено, стек = кінець пам'яті
    ldi  r24, 0                 ; гра перезапустила себе сторожем (вихід у завантажувач): він лишається ввімкненим на 16 мс
    out  MCUSR, r24             ; і скидав би чип без кінця — картинка стоїть. Завантажувача, що вимикав би його, тут немає
    ldi  r25, 0x18
    sts  WDTCSR, r25
    sts  WDTCSR, r24
    sbi  PORTD, 0               ; підтяжка, щоб відпущена лінія не «плавала»
    ldi  r24, 0x03              ; INT0 за фронтом угору — ним прокидаємось
    sts  EICRA, r24
    sbi  EIMSK, 0
    ldi  r24, 0x05              ; Power-down + дозвіл сну
    out  SMCR, r24
1:  sbic PIND, 0                ; лінія притиснута — спимо, гру ще не починали
    rjmp 2f
    sbi  EIFR, 0
    sei
    sleep
    cli
    rjmp 1b
2:
    ldi  r24, 0
    out  SMCR, r24
    ldi  r24, 0x02              ; далі INT0 ловить спад: пауза
    sts  EICRA, r24
    sbi  EIFR, 0
    ldi  r24, 0
    out  SREG, r24
.global k_jump
k_jump:
    jmp  0x0000                 ; ← ESP32 вписує сюди справжній старт гри

.global k_int0
k_int0:
    sbic PIND, 0                ; лінію вже відпущено (це пробудження або завада) — назад
    reti
    push r24
    in   r24, SREG
    push r24
    push r25
    lds  r24, EICRA
    push r24
    in   r24, SMCR
    push r24
    lds  r24, ADCSRA
    push r24
    in   r24, PLLCSR
    push r24
    lds  r24, USBCON
    push r24
    ori  r24, 0x20              ; спершу зупинити такт USB, тоді PLL: інакше Power-down не вимкне генератор
    sts  USBCON, r24
    ldi  r24, 0
    sts  ADCSRA, r24
    out  PLLCSR, r24
    lds  r24, EICRA
    ori  r24, 0x03
    sts  EICRA, r24
    ldi  r24, 0x05
    out  SMCR, r24
3:  cli
    sbic PIND, 0
    rjmp 4f
    sbi  EIFR, 0
    sei
    sleep
    rjmp 3b
4:  pop  r24                    ; USBCON — після PLL
    pop  r25
    out  PLLCSR, r25
    sbrs r25, 1                 ; PLL працював? дочекатися захоплення, але не вічно
    rjmp 6f
    push r26
    push r0
    ldi  r25, 0
    ldi  r26, 0
5:  in   r0, PLLCSR
    sbrc r0, 0
    rjmp 55f
    dec  r25
    brne 5b
    dec  r26
    brne 5b
55: pop  r0
    pop  r26
6:  sts  USBCON, r24
    pop  r24
    sts  ADCSRA, r24
    pop  r24
    out  SMCR, r24
    pop  r24
    sts  EICRA, r24
    sbi  EIFR, 0
    pop  r25
    pop  r24
    out  SREG, r24              ; I лишається 0 — його поверне reti
    pop  r24
    reti
