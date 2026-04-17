# Toyota AVC-LAN CD Changer Emulator - Hardware

## Schemat podłączenia ESP32

```
                    +12V (z radia, pin ACC)
                     |
                  [7805 lub LM1117-3.3]
                     |
                    3.3V --- ESP32 VIN
                     |
                    GND --- ESP32 GND


  AVC-LAN BUS+  ──────┬──────[100Ω]──── ESP32 GPIO 17 (TX - drive bus)
                       │
                       ├──[10kΩ]──┐
                       │          │
                       │        [10kΩ]
                       │          │
                       │         GND
                       │
                       └── ESP32 GPIO 16 (RX - read bus)


  AVC-LAN BUS-  ────── GND


  ACC (z zapłonu) ──[10kΩ]── ESP32 GPIO 4 (opcjonalnie)
```

## Opis złącza CD Changera Toyota (CN702 12P)

```
 ┌─────────────────────┐
 │ 1  2  3  4  5  6    │
 │ 7  8  9  10 11 12   │
 └─────────────────────┘

 Pin 1:  LEFT AUDIO OUTPUT (+)
 Pin 2:  AUDIO GROUND
 Pin 3:  RIGHT AUDIO OUTPUT (+)
 Pin 4:  BUS+ (AVC-LAN data)
 Pin 5:  BUS- (AVC-LAN data)
 Pin 6:  ACC (+12V switched)
 Pin 7:  LEFT AUDIO OUTPUT (-)
 Pin 8:  MUTE CONTROL
 Pin 9:  RIGHT AUDIO OUTPUT (-)
 Pin 10: GROUND
 Pin 11: NC
 Pin 12: +12V BATTERY (stałe)
```

## UWAGA: Wariant z interfejsem sprzętowym (zalecany)

Prosty odczyt GPIO może nie być wystarczająco precyzyjny.
Idealnie użyj **komparatora analogowego** (np. LM393):

```
  BUS+ ──[10kΩ]──┬── LM393 IN+
                  │
  BUS- ──[10kΩ]──┼── LM393 IN-
                  │
  LM393 OUT ─────── ESP32 GPIO 16 (z pull-up 10kΩ do 3.3V)
```

Lub użyj **transceivera IEBus** jeśli dostępny (NEC µPD72042, trudno dostępny).

## Alternatywa: prosty hardware (jak softservice.com.pl)

Schemat z softservice.com.pl dla ATmega8 (adaptacja na ESP32):

```
  BUS+ ──── 120Ω ──┬── Do ESP32 ADC/GPIO (przez dzielnik napięcia)
                    │
              NPN transistor (BC547)
                    │
          Baza ←── ESP32 GPIO (TX)
                    │
  BUS- ──── GND ────┘
```

## Zakupy:
- ESP32 DevKit v1 (~15-25 PLN)
- Rezystory: 100Ω, 2x 10kΩ (~1 PLN)
- Kondensator 100nF (~0.50 PLN)
- Stabilizator LM1117-3.3 (~3 PLN)
- Złącze Toyota CN702 (z wiązki lub adapter ~10-20 PLN)
- ALBO: adapter TE 1318774-1 (~5-10 PLN)

Opcjonalnie:
- LM393 comparator (~2 PLN)
- Moduł Bluetooth A2DP (już wbudowany w ESP32!)
