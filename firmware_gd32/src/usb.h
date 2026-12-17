#pragma once
#include <stdint.h>

/* USB-FS-Device (GD32F103 / STM32-USB-Peripherie) als class-compliant USB-MIDI-Geraet.
 * SysEx wird aus den 4-Byte-USB-MIDI-Paketen entpackt und in einen Ring gelegt. */
void usb_init(void);
void usb_isr(void);

/* SysEx-Empfang (Main-Kontext): liefert die Anzahl Bytes eines fertigen SysEx-Telegramms (F0 ... F7) oder 0. */
int  usb_sysex_get(uint8_t *dst, int max);
/* SysEx senden (Main-Kontext, blockiert bis alles raus ist oder Timeout). 0 = ok */
int  usb_sysex_send(const uint8_t *data, int len);

/* Kurze MIDI-Nachrichten (Program Change, Control Change): holt die naechste ab -> 1, sonst 0. msg = {status, d1, d2} */
int  usb_midi_get(uint8_t msg[3]);
/* Kurze Nachricht senden; wartet nur kurz und verwirft sie, wenn kein Host zuhoert. */
void usb_midi_send(uint8_t status, uint8_t d1, uint8_t d2);

typedef struct {
    volatile uint32_t resets, setups, configured, rx_packets, tx_packets, sysex_rx, errors;
    volatile uint16_t last_istr;
} usb_stats_t;
extern usb_stats_t g_usb;
