#pragma once
#include <stdint.h>
#include <stdbool.h>

#define CHAIN_BLOCK 32
#define IR_SLOTS 10
#define IR_LEN_MOOER 512                 /* samples @44.1 kHz as uploaded by the GD32 */
#define IR_LEN 560                       /* after resampling to 48 kHz (512 * 48/44.1 = 557) */

/* Parameters set from the UI bridge (main context), picked up by the audio block (PendSV). */
typedef struct {
    bool  amp_on;          /* NAM active (else bypass) */
    int   model_slot;
    float in_trim_db;      /* globaler Eingangspegel: vor Pegelanzeige, Gate und Gain */
    float in_gain_db;      /* before NAM */
    float bass_db, mid_db, treble_db, presence_db;
    bool  cab_on;
    int   ir_slot;
    int   ir_slot_r;       /* IR fuer den rechten Kanal; < 0 = wie links (kein zweiter Faltungslauf) */
    float out_db;          /* after everything */
    bool  gate_on;         /* Noise Gate vor dem NAM */
    float gate_thr_db;     /* Schwelle (dBFS am Eingang) */
    float gate_rel_ms;     /* Release */
    float gate_depth_db;   /* Absenkung bei geschlossenem Gate (positiv) */
} chain_params_t;

/* Pegel seit dem letzten Aufruf (Spitzenwerte in dBFS, <= -120 = Stille) */
typedef struct { float in_db, out_db; bool gate_open, clip; } chain_meters_t;
void chain_get_meters(chain_meters_t *m);              /* main context; setzt die Spitzenwerte zurueck */

void chain_init(void);
void chain_set_params(const chain_params_t *p);       /* main context; applied at next block */
void chain_get_params(chain_params_t *p);
void chain_load_ir(int slot, const float *h, int len); /* main context, 44.1 kHz Mooer-IR (wird resampled) */
void chain_load_ir48(int slot, const float *h, int len); /* main context, IR bereits mit 48 kHz */
void chain_clear_model(void);                         /* main context; kein Modell -> Bypass */
int  chain_has_model(void);
void chain_set_model(const float *weights, float trim_db); /* main context; Wechsel im naechsten Audio-Block */
void chain_process(const float *in, float *outl, float *outr, int n);/* audio context, n == CHAIN_BLOCK */
int  chain_ir_valid(int slot);
