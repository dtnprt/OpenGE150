#pragma once
#include <stdint.h>
/* QSPI-NOR-Zugriff ueber FlexSPI-IP-Kommandos. Alle Funktionen laufen aus dem ITCM (.ramfunc) mit gesperrten
 * Interrupts, weil waehrenddessen kein XIP-Lesen moeglich ist. Schreiben/Loeschen ist auf den Benutzerbereich
 * beschraenkt (Offsets relativ zu 0x60000000), die Firmware selbst ist dadurch geschuetzt. */
#define QSPI_BASE_ADDR   0x60000000u
#define QSPI_USER_START  0x00080000u      /* Profilpaket (PACK_ADDR - QSPI_BASE_ADDR) */
#define QSPI_USER_END    0x00100000u      /* exklusiv: 512 KB Benutzerbereich */
#define QSPI_SECTOR      4096u
/* Zwischenspeicher fuer Firmware-Updates ueber USB: das neue Image wird hierhin geladen, geprueft und dann mit
 * qspi_install() aus dem RAM ueber den Firmwarebereich (0 .. QSPI_FW_MAX) kopiert. */
#define QSPI_STAGE_START 0x00200000u
#define QSPI_STAGE_END   0x00280000u      /* exklusiv: 512 KB */
#define QSPI_FW_MAX      0x00080000u      /* groesstes zulaessiges Firmware-Image */

int qspi_jedec(uint32_t *id);                              /* 0 = ok; id = Manufacturer | Type<<8 | Capacity<<16 */
int qspi_erase_4k(uint32_t off);                           /* off 4K-aligned, im Benutzerbereich */
int qspi_program(uint32_t off, const uint8_t *d, uint32_t n);   /* d muss im RAM liegen */
/* Firmware-Image aus dem Zwischenspeicher (Offset stage_off, len Byte) ueber den Flashanfang kopieren und neu starten.
 * Laeuft komplett aus dem ITCM; kehrt nicht zurueck. Der Aufrufer muss das Image vorher vollstaendig geprueft haben. */
void qspi_install(uint32_t stage_off, uint32_t len);
