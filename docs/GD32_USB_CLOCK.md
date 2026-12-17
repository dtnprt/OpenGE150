# GD32: Takt, USB und Timer (aus der Original-Firmware V1.3.8)

Quelle: `re/decomp/GE150_GD32F103_v1.3.8.c` (Ghidra-Basis 0x08000000, **echte Adresse = Decompile-Adresse + 0x4000**; Adressen unten
sind Decompile-Adressen, wenn nicht anders vermerkt). Konstanten (Deskriptoren) liegen im Image ARMCC-komprimiert und wurden mit
`re/tools/gd32_ramdump.py` (Scatterload in Unicorn) aus dem RAM gelesen. Konfidenz: **[S]** sicher, **[V]** vermutet.
Nur Analyse, nichts am Gerät getan.

## 1. Takt (`main`, HAL-Stil, Aufruf @ 0x0800FA..; Struktur in `FUN_0800e170` / `FUN_0800ded8` / `FUN_0800ddac`) [S]
| Größe | Wert | Herleitung |
|---|---|---|
| Quelle | **HSE-Quarz 8 MHz** (`HSE_VALUE` = 0x007A1200 im Literalpool @ 0x0800E09C/E168), HSI zusätzlich an | OscInit: Typ 1 (HSE), HSEState 0x10000 (ON), PREDIV /1, HSIState 1 |
| PLL | Quelle HSE, **×9** (PLLMUL 0x1C0000) → **SYSCLK 72 MHz** | OscInit: PLLState 2, PLLSource 0x10000 |
| SYSCLK-Quelle | PLL | ClkInit: ClockType 0xF, SYSCLKSource 2 |
| AHB (HCLK) | /1 = 72 MHz | AHBCLKDivider 0 |
| APB1 (PCLK1) | **/2 = 36 MHz** (Timer-Takt dort 72 MHz) | APB1CLKDivider 0x400 |
| APB2 (PCLK2) | /1 = 72 MHz | APB2CLKDivider 0 |
| Flash-Latency | **2 Waitstates** | `HAL_RCC_ClockConfig(..., 2)` |
| USB | **PLL / 1,5 = 48 MHz** (USBPRE = 0) | PeriphClkInit: PeriphClockSelection 0x12 (ADC|USB), UsbClockSelection 0 |
| ADC | **PCLK2 / 6 = 12 MHz** (ADCPRE 0x8000) | ADCClockSelection 0x8000 |
| SysTick | Reload = HCLK/1000 → 71999 (1 ms), Quelle HCLK (`FUN_0800EB18(SystemCoreClock/1000)`, `FUN_0800EAFE(4)`) | SystemCoreClock @ RAM 0x20001650 |
- **HSE-Start:** Timeout 100 ms (HAL-Tick, `FUN_0800E170`), PLL-Lock-Timeout 2 ms, Taktumschaltung 5000 ms. Schlägt etwas fehl,
  endet `main` in einer **Endlosschleife (kein Fallback auf HSI)** [S].
- SysTick-/HAL-Tick läuft vor dem RCC-Aufruf (HAL_Init `FUN_0800D520`, nutzt zuerst HSI 8 MHz).
- NVIC-Prioritätsgruppierung: HAL-Standard (Gruppe 4) [V].

## 2. USB [S, wenn nicht anders vermerkt]
- Treiber: ST-USB-Device-Lib + HAL-PCD (`usbd_conf.c`: `FUN_080218F4`, Fehlerstelle Zeile 0x119), Instanz **USB @ 0x40005C00**, Full-Speed,
  8 Endpoints, kein SOF, kein LPM, kein BCD.
- **MSP-Init** (`FUN_0800DAD8`): `RCC_APB1ENR |= 0x800000` (USBEN), `NVIC SetPriority(IRQ20, 0)`, Enable **IRQ 20 = USB_LP_CAN1_RX0**.
  Es gibt **keine** GPIO-Konfiguration für PA11/PA12 (macht die USB-Peripherie selbst) und **keinen Pin für den D+-Pull-up**
  (kein Schreibzugriff auf PA12 gefunden). D+-Pull-up daher vermutlich extern fest verdrahtet [V]. Konsequenz: Re-Enumeration
  nach dem Start nur über Peripherie aus/ein, nicht über einen Pull-up-Pin.
- **Paketspeicher (PMA, `HAL_PCDEx_PMAConfig`):** EP0 OUT 0x18, EP0 IN 0x58 (je 64 B, Puffertabelle 0x00..0x17), **EP1 IN 0x100**,
  **EP2 OUT 0x140** (je 64 B).
- **Deskriptoren (aus dem RAM nach Scatterload, @ 0x200016B4 ff.):**
  - Device: USB 2.0, Klasse 0 (pro Interface), **EP0 MaxPacket 64**, **VID 0x0483, PID 0x5703**, bcdDevice 0x00C8, iManufacturer 1,
    iProduct 2, iSerial 3, 1 Konfiguration.
  - Config: Länge 41, 1 Interface, Attribute 0xC0 (self-powered), 100 mA. Interface 0: Klasse 3 (HID), Subklasse/Protokoll 0, 2 Endpoints,
    HID-Descriptor 1.10, 1 Report-Descriptor der Länge 27.
  - **EP1 IN 0x81**: Interrupt, **64 B**, Intervall 2 ms. **EP2 OUT 0x02**: Interrupt, **64 B**, Intervall 2 ms.
  - Report-Descriptor (27 B): Usage Page Generic Desktop, Usage 0, Collection Application, Logical 0..255, **Input 64 × 8 Bit**
    und **Output 64 × 8 Bit**, **ohne Report-ID**.
  - Strings (ASCII-Tabelle im Image, Pascal-Länge vorn): Manufacturer „STMicroelectronics" (@ 0x0802150B), Product „GE150" (@ 0x08021533),
    Config „HID Config" (@ 0x080214AF), Interface „HID Interface" (@ 0x080214DB). **Serial-String nicht gefunden** (kein Zugriff auf die
    Geräte-ID 0x1FFFF7E8 im Image) [V: konstant oder zur Laufzeit erzeugt].
- Genutzte Interrupts (Vektortabelle, echte Adressen; alle anderen = Default 0x08004163):

| Vektor | IRQ | Name | Handler (echt / Decompile) | Zweck |
|---|---|---|---|---|
| 2…6, 11, 12, 14, 15 | – | NMI, HardFault, MemManage, BusFault, UsageFault, SVC, DebugMon, PendSV, SysTick | u. a. SysTick 0x08024055 / 0x08020054, PendSV 0x080214B1 | Standard |
| 17 | 1 | **PVD** (Power-Fail, EXTI-Linie 16) | 0x0801EAAD / 0x0801AAAC | Bei Spannungsabfall: Timer stoppen, LEDs/Backlight, `FUN_08018084(0)` [V: Einstellungen sichern] |
| 27 | 11 | DMA1_Channel1 | 0x080069DD / 0x080029DC | ADC1-DMA (Poti/Pedal), `FUN_08018548` aktiviert Kanal + IRQ |
| 36 | 20 | **USB_LP_CAN1_RX0** | 0x08026769 / 0x08022768 | USB |
| 45 | 29 | TIM3 | 0x08024B51 / 0x08020B50 | zeigt direkt vor dem TIM6-Handler, teilt dessen Code [V]; TIM3 wird sonst nicht benutzt |
| 53 | 37 | **USART1** | 0x08025295 / 0x08021294 | Empfang vom RT1052 (RXNEIE) |
| 55 | 39 | USART3 | 0x08025405 / 0x08021404 | nicht initialisiert gefunden [V: Rest] |
| 56 | 40 | EXTI15_10 | 0x0800AD8D / 0x08006D8C | Prio 3 aktiviert; leert nur ein Pending-Bit, ruft Folgefunktionen [V: Taster/Power] |
| 70 | 54 | **TIM6** | 0x08024B55 / 0x08020B54 | 1-kHz-UI-Tick (Tastenmatrix, LEDs, Menüs) |

## 3. Timer, UART, SPI – Abhängigkeiten von 72 MHz [S]
| Peripherie | Konfiguration | Taktabhängigkeit |
|---|---|---|
| **TIM6** (0x40001000) `FUN_08018838` | Prescaler 71, Periode 999, Takt intern, **Update-IRQ 1 kHz**; Timer-Takt 72 MHz | bei 72 MHz exakt 1 ms |
| **TIM2** (0x40000000) `FUN_08018764` | Prescaler 71, Periode 999 (1 kHz PWM), **PWM-Modus 1, Kanal 1, Pulse = 999 − Helligkeit·999/20**, GPIO **PA15 = AF-Push-Pull**, **AFIO_MAPR |= 0x100 (TIM2 Partial-Remap 1: CH1 → PA15)** | **Das Backlight wird per PWM gedimmt**, nicht nur ein/aus. Helligkeits-Zähler @ RAM 0x20001238 (Zahl 0…20) |
| **USART1** `FUN_080188B8` | 115200 8N1, TX+RX, **IRQ 37 (Prio 2)**, RXNE-IRQ an, danach UE | PCLK2 = 72 MHz → BRR = 625 |
| **SPI2** `FUN_08018704` | Master, 2-Draht, 8 Bit, Mode 0, Soft-NSS, MSB zuerst, **Prescaler /4** | PCLK1 = 36 MHz → **9 MHz** |
| **ADC1** `FUN_080184BC` | Scan 2 Kanäle (11 = PC1, 12 = PC2), DMA1_Ch1 | ADC-Takt 12 MHz (PCLK2/6), lange Abtastzeit |
| SysTick | 1 ms (HAL-Tick) | HCLK 72 MHz |
- `AFIO_MAPR` wird in `main` mit `& 0xFFFFFCFF | 0x7000100` geschrieben: **SWJ_CFG = 7 (JTAG und SWD aus)** + TIM2-Remap 1 [S]
  (die ältere Notiz „SWJ_CFG = 4" in `GD32_INPUTS.md` ist demnach ungenau; beide Werte schalten SWD ab).
- Start der Peripherie in `main` (Reihenfolge): HAL_Init → RCC → SysTick → GPIO (`FUN_08018574`) → SPI2 → 595 → TIM2/PWM → DMA/ADC →
  TIM6 → USART1 → … → NVIC (PVD, EXTI15_10 Prio 3, USB) → Menüsystem.

## 4. Folgerungen für unsere Firmware (72-MHz-Umstieg)
1. **PLL-Aufbau:** HSE (8 MHz) an, PLL ×9, Flash-Latency 2 **vor** Umschalten, APB1 /2, ADCPRE /6, USBPRE /1,5, dann SYSCLK = PLL.
   Fallback auf HSI einbauen (Original hängt sich auf).
2. **Delay-Schleifen** im Testcode sind für 8 MHz kalibriert (~1000 Durchläufe/ms); bei 72 MHz Faktor ~9 → besser TIM6 oder SysTick.
3. **ADC** darf nach dem Umstieg nur mit PCLK2/6 laufen (heute /2 des 8-MHz-Takts).
4. **Backlight** als PWM über TIM2_CH1 auf PA15 mit `AFIO_MAPR.TIM2_REMAP = 01`; active-low: Pulse = 999 − Helligkeit.
5. **USB für MIDI/SysEx:** USB-Takt 48 MHz verlangt exakt 72 MHz PLL (Teiler 1,5). Es gibt keinen D+-Pull-up-Pin; Gerät erscheint
   beim Aktivieren der USB-Peripherie. IRQ 20 (USB_LP_CAN1_RX0), PMA 512 Byte (0x40006000), Endpoint-Aufteilung frei wählbar
   (Original: EP1 IN / EP2 OUT je 64 B). Für USB-MIDI genügen Bulk-Endpoints (z. B. EP1 IN 64 B + EP1 OUT 64 B).
6. **Vollständige Vektortabelle**: Original belegt 76 Einträge; wir haben 106, passt (siehe `firmware_gd32/src/startup.c`).
7. **PVD-Interrupt (IRQ 1)** ist im Original aktiv (Stromausfall-Behandlung) – bei eigenem Settings-Speicher im Flash sinnvoll nachbauen [V].

## 5. Offen
- Welchen RCC-/Taktzustand der **Bootloader** vor dem App-Sprung hinterlässt (läuft unsere App derzeit auf HSI 8 MHz oder schon mit PLL?).
  Beim nächsten Gerätetest `RCC_CR`/`RCC_CFGR` im Display anzeigen.
- Serial-String der HID-Schnittstelle, Zweck von EXTI15_10 (Linien) und USART3.
