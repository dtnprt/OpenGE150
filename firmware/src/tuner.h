#pragma once
/* Stimmgeraet: Tonhoehenerkennung (NSDF nach McLeod) auf dem 4:1-dezimierten Eingang (12 kHz). */
void tuner_set(int on);                          /* main context */
int  tuner_active(void);                         /* audio context: Ausgang stumm solange aktiv */
void tuner_feed(const float *in, int n);         /* audio context, n Eingangssamples (48 kHz), n % 4 == 0 */
/* main context: Frequenz in 0,1 Hz (0 = kein Ton) und Sicherheit 0..127 */
void tuner_pitch(unsigned *hz10, unsigned *conf);
