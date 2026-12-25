#pragma once
#include <stdint.h>
/* Profilpaket im QSPI-Flash (Format: tools/make_pack.py). Modelle und IRs werden direkt aus dem XIP-Flash gelesen. */
#define PACK_ADDR 0x60080000u

int         profiles_init(void);                    /* prueft Magic/CRC; 0 = Paket ok (das des Nutzers, sonst das eingebaute Demo) */
int         profiles_user_status(void);             /* Ergebnis fuer das Paket des Nutzers: 0 = ok, <0 = keins/ungueltig */
int         profiles_model_count(void);
int         profiles_ir_count(void);
const char *profiles_model_name(int i);
const float *profiles_model_weights(int i);          /* 1871 floats (A2-Lite) */
float       profiles_model_trim_db(int i);
const char *profiles_ir_name(int i);
const float *profiles_ir_taps(int i, int *len);      /* 48 kHz */
