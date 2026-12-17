# GD32: Tastermatrix, 74HC595 und LEDs (aus der Original-Firmware V1.3.8)

Quelle: `re/decomp/GE150_GD32F103_v1.3.8.c` (Ghidra-Basis 0x08000000, **echte Adresse = Decompile-Adresse + 0x4000**).
Portbasen aus den Literalpools gelesen (0x40010800 = GPIOA, 0x40010C00 = GPIOB, 0x40011000 = GPIOC, 0x40011400 = GPIOD).
Konfidenz: **[S]** sicher (direkt im Code), **[V]** vermutet.

## 1. Tastenmatrix (Funktion @ 0x08010F1C-Bereich, Aufruf alle ~13 Ticks) [S]
- **Zeilen (Ausgang):** PA7 (GPIOA Maske 0x80) und PC5 (GPIOC Maske 0x20), im Ruhezustand beide High.
- **Spalten (Eingang, Pull-up, aktiv Low):** PD2, PC4, PC12.
- Ablauf: PA7 = Low, PC5 = High, **2 ms warten**, Spalten lesen -> Bit 0 (PD2), 1 (PC4), 2 (PC12).
  Dann PA7 = High, PC5 = Low, **2 ms warten**, Spalten lesen -> Bit 3 (PD2), 4 (PC4), 5 (PC12).
  Danach beide Zeilen High und direkt lesen: Bit 6 = PA8 (Fußtaster links), Bit 7 = PB11 (Fußtaster rechts),
  Bit 8 = PC6 (unterer Encoder-Taster), Bit 9 = PC3 (oberer Encoder-Taster), Bit 10 = PC10 (siehe unten).
- Das Tastenwort wird gegen das vorige Wort entprellt (zwei gleiche Lesungen in Folge) und per Flanke ausgewertet.
- Es sind **6 Matrixtasten** (2 Zeilen x 3 Spalten). Die Zuordnung zu den Beschriftungen steht nicht im Code,
  muss am Gerät gemessen werden. Bit 0/1/3/4/5 schalten Menüseiten (`*pbVar5` = Seite), Bit 2 ist Teil derselben Gruppe.
- **Warum die Durchgangssuche (v0.8) nichts sah:** Das Original wartet 2 ms nach jedem Zeilenwechsel, v0.8 nur
  wenige µs. Vermutlich hängen an den Spalten Entprell-Kondensatoren (RC) [V]. Nächster Test: Original-Scan 1:1
  nachbauen (Zeilen PA7/PC5, Spalten PD2/PC4/PC12, 2 ms Wartezeit).
- Encoder (separat, nicht in der Matrix): oben PA0/PA1, unten PC7/PC8 [S, am Gerät bestätigt].
- Bit 10 (PC10): in `MX_GPIO_Init` als **Ausgang** konfiguriert (GPIOC 0xC00 = PC10/PC11, Push-Pull). Das Lesen liefert
  dann nur den Ausgangspegel. Der Code spiegelt Bit 10 auf PC0 (Low, wenn Bit 10 gesetzt). Bedeutung unklar [V]:
  evtl. Bypass-/Pedal-Schaltlogik.

## 2. 74HC595 (LEDs der 9 Effektblöcke) [S]
- Anschluss über **SPI2** (HAL-Handle @ RAM 0x20005014): **SCK = PB13, MOSI = PB15**, Master, 8 Bit, Mode 0, MSB first, Takt /4.
- **Latch (RCLK) = PA2** (GPIOA Maske 0x04): vor dem Senden Low, nach dem Senden High (`FUN_08018084`, `FUN_0802C9E0`).
  OE vermutlich fest auf Masse [V].
- Dasselbe SPI2 wird auch für den SPI-Flash genutzt; dessen **CS = PA3** (GPIOA Maske 0x08) [S].
- Es wird **ein Byte** gesendet. Bit 7 geht zuerst raus und landet bei MSB-first im letzten Ausgang (QH), Bit 0 bei QA [V].
- **Zuordnung Block -> LED:**

| Block (UI-Seite) | LED |
|---|---|
| FX/COM | 595 Bit 7 |
| DS/OD | Bit 6 |
| AMP | Bit 5 |
| CAB | Bit 4 |
| NS | Bit 3 |
| EQ | Bit 2 |
| MOD | Bit 1 |
| DELAY | Bit 0 |
| **REVERB** | **PA5 direkt** (High = an), nicht am 595 |

  Herleitung: `FUN_0801982c` bildet die UI-Seiten 6..14 auf die Masken 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01, 0x100 ab;
  Seite 6 + k = Block k in der UI-Reihenfolge (FX/COM ... REVERB). [S für die Masken, V für die Q-Reihenfolge]
- **Helligkeit per Zeitmultiplex:** Ein Timer-Tick (`FUN_0802C9E0`) zählt bis 9/10. Bei Zählerstand 9 geht Wort A
  (`0x2000163C`) raus, danach Wort B (`0x2000163E`). Bit 8 des jeweiligen Worts schaltet PA5. Aktivierte Blöcke stehen in A,
  der gerade angezeigte Block in A und B (heller). Das 595-Byte wird nur gesendet, wenn es sich geändert hat (Schattenbyte `0x20001638`).

## 3. Direkt angeschlossene LEDs [S/V]
- Alle als Push-Pull-Ausgang, **High = an**. Zum Start stehen PA4, PA5, PA13, PA14 auf Low.
- **PA5** = REV-/REVERB-Block-LED (siehe oben) [S].
- **PA4, PA6, PA13, PA14** sind die weiteren LEDs (TAP, EXP, RHYTHM und eine vierte). Der Testbildschirm schaltet genau diese
  vier gemeinsam und liest sie zurück [S]. Die Zuordnung der Namen ist nicht im Code erkennbar [V].
  Aus dem Gerätetest (Sammeltest mit PA2-7 blinkte REV, TAP, EXP, nicht RHYTHM) folgt: **RHYTHM = PA13 oder PA14** [V],
  TAP und EXP liegen auf PA4 und PA6.
- **PA13/PA14 sind die SWD-Pins.** Das Original schaltet SWD ab (`AFIO_MAPR |= 0x04000000`, also SWJ_CFG = 4), erst dann sind sie
  als LED-Ausgang nutzbar. Mit SWD an (unsere Testfirmware, SWJ_CFG = 2) bleiben sie unberührt.

## 4. Weitere Ausgänge (unklar) [V]
`MX_GPIO_Init` setzt außerdem PB0-PB10, PB12, PC0, PC9-PC11, PC13-PC15 als Ausgänge. Display-Bus und Backlight sind belegt,
PC0/PC9/PC10/PC11/PB10/PB12 haben keinen erkennbaren Zweck im Anzeigecode, passen aber zu Relais/Analogschalter (Bypass), Mute
oder Peripherie-Freigabe. Pegel beim Start: PC9 Low, PC10 Low, PB10/PB12 High, PC0 High.

## 5. IR-Sensor U12
Im GD32-Code **nicht erkennbar**: kein Timer-Input-Capture, keine EXTI-Auswertung für ein IR-Signal. Er hängt entweder an einem Pin
ohne Software-Unterstützung oder gar nicht an einem Pin, den der GD32 liest. Der Expression-Pedal-Wert (`PADEL`) kommt über ADC1.
