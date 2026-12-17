#pragma once
#include <stdint.h>
/* Upload-Protokoll GD32 -> RT1052 (UART, Bulk-Rahmen mit Startbyte 0xFD):
 *   FD cmd lenL lenH payload[len] crcL crcH     CRC16-CCITT-FALSE (Init FFFF, Poly 1021) ueber cmd..payload
 * Antwort: FD (0x80|cmd) lenL lenH status payload.. crc16   (status 0 = ok, <0 Fehler als int8)
 *   01 INFO   -> proto u8, jedec u32, user_start u32, user_end u32, pack_status i8, n_models u8, n_irs u8
 *   02 NAME   kind u8 (0 Modell, 1 IR), idx u8 -> name[40]
 *   10 ERASE  addr u32 (4K-aligned, Offset ab 0x60000000)
 *   11 WRITE  addr u32 + Daten (max 256)
 *   12 CRC    addr u32, len u32 -> crc32 u32
 *   13 APPLY  Paket neu einlesen und aktivieren
 *   14 INSTALL len u32, crc32 u32: Firmware-Image aus dem Zwischenspeicher (QSPI_STAGE_START) pruefen; bei Erfolg Antwort 0,
 *              danach (nach dem Senden) ueber den Firmwarebereich kopieren und Reset. Fehler: -5 Laenge, -6 CRC,
 *              -7 Boot-Header weicht vom laufenden ab, -8 Vektortabelle unplausibel.
 * INFO liefert zusaetzlich (ab Byte 17) stage_start u32, stage_end u32 (Protokoll 2). ERASE/WRITE gehen nur in den
 * Benutzerbereich und den Zwischenspeicher, CRC darf alles unterhalb stage_end lesen.
 */
#define OTA_START 0xFD
#define OTA_MAX_PAYLOAD 300

uint16_t ota_crc16(const uint8_t *p, uint32_t n);
/* f: kompletter Rahmen (n Byte). Schreibt die Antwort nach reply, liefert deren Laenge (0 = keine Antwort). */
int ota_handle(const uint8_t *f, int n, uint8_t *reply);
int ota_frame_total(const uint8_t *hdr4);     /* Gesamtlaenge aus den ersten 4 Bytes, <0 wenn ungueltig */
void rt_load(uint8_t *avg_pct, uint8_t *max_pct, uint16_t *under, uint16_t *over);   /* Rechenlast (Fenster ~0,7 s), implementiert in main.c */
uint32_t ota_take_install(void);              /* Laenge des freigegebenen Firmware-Images (0 = keins); setzt zurueck */
