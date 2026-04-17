# Toyota Avensis T25 - Radio W58831 - Diagnostyka i CD Changer Emulator

## 1. TRYB DIAGNOSTYCZNY RADIA (LAN Check Mode)

### Wejście w tryb diagnostyczny:
1. **Wyłącz audio** (radio OFF)
2. Przekręć kluczyk na **ACC** (nie uruchamiaj silnika)
3. Trzymając **jednocześnie przyciski preset "1" i "6"**, naciśnij **"CD" 3 razy**
4. Radio zapiszczy 3 razy i wejdzie w tryb serwisowy (~40 sekund skan)

### Co oznaczają kody:

| Kod | Urządzenie | Adres fizyczny |
|-----|-----------|---------------|
| P160 | AUDIO H/U (główna jednostka) | 0x160 |
| P190 | AUDIO H/U (drugi moduł) | 0x190 |
| P240 | CD-CH2 (zmieniarczka slot 2) | 0x240 |
| P360 | CD-CH1 (zmieniarczka slot 1) | 0x360 |

### Statusy diagnostyczne:

| Status | Znaczenie |
|--------|-----------|
| **GOOD** | Urządzenie odpowiada poprawnie |
| **CHEC** | Błąd komunikacji - urządzenie jest ale nie odpowiada prawidłowo |
| **NCON** | No Connection - urządzenie nie odpowiedziało na "Diagnosis Mode ON Request" |
| **AUX --** | AUX nie wykryty / brak aktywnego CD changera |

### Twój problem: P160, AUX --, GOOD, NOE6/NOE8

**Co widzisz na wyświetlaczu:**
- **P160** = adres Head Unit (0x160) - radio skanuje samo siebie
- **GOOD** = radio samo się widzi (bo zawsze odpowie sobie)
- **AUX --** = radio NIE widzi żadnego CD changera, więc nie ma źródła AUX
- **NOE6** (box podłączony) = prawdopodobnie "Number of Errors" lub kod wewnętrzny
- **NOE8** (box odłączony) = więcej błędów bo zero odpowiedzi

Różnica NOE6 vs NOE8 mówi jedno: **box COKOLWIEK robi na magistrali** (bo mniej błędów z nim),
ale **nie robi tego POPRAWNIE** - nie finalizuje rejestracji.

**UWAGA**: Nie widzisz NCON bo Twoje radio prawdopodobnie wyświetla inny format niż radyjka
z Corolli. Format diagnostyczny różni się między modelami W58xxx.

---

## 2. RESET RADIA

### Soft Reset:
- Przytrzymaj przycisk **POWER** przez ~10 sekund

### Hard Reset (kasowanie pamięci błędów):
1. **Odłącz klemę ujemną akumulatora** na minimum 30 minut
2. Podłącz z powrotem
3. Radio zresetuje się do stanu fabrycznego (stracisz ustawienia stacji)

### Reset błędów LAN (bez odłączania akumu):
1. Wejdź w tryb diagnostyczny (procedura powyżej)
2. Poczekaj aż skan się zakończy
3. Wyjdź z trybu diagnostycznego: **naciśnij dowolny przycisk preset**
4. Radio wyśle pakiet "LAN restart" (`broadcast: 160 -> FFF: 12 01 01`)
5. Wyłącz i włącz radio

---

## 3. DLACZEGO CHIŃSKI BOX NIE DZIAŁA

### Jak naprawdę działa "handshake" (korekta!):

**Radio NIE CZEKA i NIE BLOKUJE SIĘ na handshake!**

Radio działa tak:
1. Broadcastuje **"any device in use"** (`0x160->0xFFF: 12 01 46`) **co ~10 sekund, NON-STOP**
2. Jeśli ktokolwiek odpowie prawidłowo - radio go rejestruje
3. **Stan rejestracji PRZEŻYWA restart** - raz zarejestrowany CD changer działa do odłączenia akumu
4. Radio NIE wymaga handshake żeby grać - wystarczy wysłać komendę aktywacji

Ale chiński box i tak musi:
- Rozumieć magistralę AVC-LAN (timing, adresację, ACK)
- Odpowiadać na PING/status żeby radio pokazało GOOD zamiast błędów
- Broadcastować status CD żeby radio wiedziało co wyświetlić

### Sekwencja która POWINNA działać:
```
1. Radio non-stop broadcastuje "any device in use" co 10s
2. CD Changer wysyła PLUG: BRO 360->1FF: 01 11 13 63
3. Radio odpowiada PLUG ACK: UNI 160->360: 00 25 63 E0
4. Radio wysyła Enable_Function_Req: UNI 160->360: 00 11 63 42
5. CD Changer odpowiada Enable_Function_Resp: UNI 360->160: 00 63 11 52 01
6. CD Changer broadcastuje status: BRO 360->1FF: 63 31 F1 01 10 01 01 00 00 00 C0
```

### Wymuszenie ponownego skanu:
- **Skan diagnostyczny** (1+6 + CD×3) to osobna rzecz - tylko do diagnostyki
- **Do normalnej pracy NIE TRZEBA skanu** - radio i tak broadcastuje non-stop
- **Hard reset** (odcięcie akumu ~30 min) kasuje zapamiętany stan i radio szuka od nowa
- Jeśli box NIGDY nie działał: problem jest w boksie, nie w radiu

### Co spróbować z chińskim boxem:
1. **Zmostkowanie ACC** - spróbuj OBA warianty (z mostkiem i bez) - radio i tak nadaje non-stop
2. **Odłącz box** -> **Hard reset radia** (odłącz akumulator 30 min) -> Podłącz box -> Włącz
3. **Otwórz box** - szukaj DIP switchy, jumperów, oznaczenia chipa na PCB

---

## 3A. PEŁNA ANALIZA: DLACZEGO CHIŃSKI ADAPTER SINOCMP NIE DZIAŁA

### Produkt: SINOCMP BT5.0 Toyota/Lexus Bluetooth Adapter
- AliExpress item: `1005009203679288`
- Sklep: SINOCMP Car Parts & Accessories Store
- Deklarowana kompatybilność: Toyota/Lexus 2003–2011, 6+6 pin (12-pinowy złącze)
- W reviews: działa u ludzi na Auris E15, niektórych Corollach

### Potencjalne przyczyny awarii (od najbardziej prawdopodobnej):

#### PRZYCZYNA #1: Kompatybilność złącza 6+6 pin vs wariant radia

Toyota w latach 2003–2011 używała **kilku wariantów** wtyku na tyle radia:
- **Mały 6+6 pin** (najpopularniejszy) — 12 pinów w dwóch rzędach po 6
- **Duży 5+7 pin** — 12 pinów ale inny rozkład (starsze modele)
- **20-pin** — tylko w najstarszych systemach (przed 2003)
- **Molex 28-pin** — w niektórych nawigacjach TNS

**Avensis T25 z radiem W58831** powinien mieć 6+6 pin. Ale:
- W58831 to radio europejskie — mogło mieć **inny pinout** niż japońskie/US modele
- Chiński adapter SINOCMP jest projektowany **głównie pod japoński/US rynek**
- **Kluczowe piny mogą być zamienione** nawet przy prawidłowym fizycznym złączu

**SPRAWDŹ:** Czy wtyczka adaptera pasuje mechanicznie? Jeśli wchodzi ciasno lub trzeba siłować — ZŁY wariant złącza.

#### PRZYCZYNA #2: Nieprawidłowy timing AVC-LAN

AVC-LAN (IEBus Mode 1) wymaga **precyzyjnego timingu**:
- Bit `0`: ~33µs driven + ~7µs floating = ~39µs
- Bit `1`: ~20µs driven + ~20µs floating = ~39µs
- Start bit: ~169µs
- Tolerancja: **±3µs** (to BARDZO mało!)

Tanie chińskie klony używają:
- Taniego MCU (np. STC15, CH340-family, HT66 series)
- Bez dedykowanego IEBus transceivera (oszczędność $0.50)
- Software bit-banging zamiast hardware IEBus controllera
- Kwarc/oscylator może nie być 6.291 MHz (standardowy IEBus) — to daje drift

**Efekt:** Box „prawie" gada na magistrali (widać mniej błędów NOE6 vs NOE8), ale:
- Timing jest lekko off → radio odbiera ramki ale z błędami parzystości lub ACK
- CRC/parity check w radiu failuje → radio ignoruje pakiety
- **To by tłumaczyło dokładnie Twoje objawy**: box coś robi (NOE6 < NOE8), ale radio go nie rejestruje

#### PRZYCZYNA #3: Zły adres urządzenia / Device ID

CD changer emulator musi rejestrować się pod konkretnym adresem:
- `0x360` = CD-CH1 (primary) ← **to jest standardowy adres**
- `0x240` = CD-CH2 (secondary)

Tanie Chinese adaptery mogą:
- Rejestrować się pod `0x240` zamiast `0x360` (albo odwrotnie)
- W58831 europejskie może oczekiwać **tylko** `0x360`
- Albo box używa zupełnie innego adresu (błąd firmware)

#### PRZYCZYNA #4: Brak odpowiedzi na broadcast HU

Radio W58831 broadcastuje ciągle `0x160->0xFFF: 12 01 46` ("any device in use?").
Chiński box:
- Może nie rozumiemieć tego formatu → nie odpowiada
- Może odpowiadać **za wolno** (po timeout radija, który wynosi ~50ms)
- Może odpowiadać prawidłowo ale nie kontynuować sekwencji PLUG → rejestracja nie dochodzi do skutku

#### PRZYCZYNA #5: Firmware pod inny model radia

SINOCMP reklamuje "2003–2011" ale to **ogromny zakres**:
- Radyjka z 2003 (1. generacja AVC-LAN) vs 2011 (późna generacja) mają **różne sekwencje komend**
- W58831 to radio z ~2005 roku → może oczekiwać starszej wersji protokołu
- Firmware boxa mógł być skalibrowany pod nowsze radio (np. Auris E15 to 2007-2012)
- Różnice w protokole: kolejność komend, format statusu CD, ilość slotów

### KROKIT TROUBLESHOOTINGU (PRAKTYCZNE):

#### Krok 1: Weryfikacja fizyczna
```
□ Sprawdź czy wtyczka wchodzi DOKŁADNIE bez siły
□ Sprawdź pinout z multimetrem:
  - Pin 6 (ACC): powinno być ~12V z kluczykiem na ACC
  - Pin 10 (GND): ciągłość z masą samochodu
  - Pin 4 (BUS+): w spoczynku ~2.5V do GND
  - Pin 5 (BUS-): w spoczynku ~2.5V do GND
  - BUS+ minus BUS- w idle: < 20mV (logiczne 1)
□ LED na boxie: czy świeci? Mruga? Kolor?
□ Sprawdź temperaturę boxa po 5 min — ciepły = procesor pracuje
```

#### Krok 2: Hard reset radia + ponowna próba
```
□ Odłącz chiński box
□ Odłącz klemę „-" akumulatora na 30 minut
□ Podłącz klemę
□ Podłącz chiński box (BEZ mostka ACC — niech ACC idzie normalnie)
□ Kluczyk na ACC → czekaj 60 sekund
□ Włącz radio → czekaj 2 minuty
□ Czy na wyświetlaczu pojawia się cokolwiek (CD, DISC, TRACK)?
  TAK → box żyje, ale może mieć inny problem
  NIE → przejdź do kroku 3
```

#### Krok 3: Z mostkiem ACC i bez — porównanie
```
□ Powtórz krok 2 Z mostkiem ACC
□ Porównaj: czy reakcja inna? Inny wyświetlacz? Inne kody NOE?
□ Sprawdź oba warianty w trybie diagnostycznym (1+6+CD×3)
```

#### Krok 4: Otwórz box — inspekcja PCB

**WYNIKI INSPEKCJI (wykonane 15.04.2026):**
- Główny MCU: LQFP ~32 pin, oznaczenie nieczytelne (zatarte/nieoznaczone)
- Chip SOP-8: pamięć Flash SPI (firmware BT) — NIE transceiver IEBus
- **BRAK dedykowanego transceivera IEBus** → najtańsza implementacja, bit-banging
- **BRAK kwarcu/oscylatora po ŻADNEJ stronie** → MCU na wewnętrznym RC oscillatorze
- Header 2×3 niepolutowany = port programowania (ICSP/SWD)
- Brak DIP switchy, brak jumperów
- Druga strona PCB: nic dodatkowego

**WERDYKT: To jest główna przyczyna awarii.**

Wewnętrzny RC oscylator w MCU ma typową tolerancję **±1–5%** i **drift z temperaturą ±2%**.
IEBus wymaga timingu ~39µs per bit z tolerancją ±3µs (±7.7%).

Na papierze się mieści, ale w praktyce:
- RC drift + jitter z przerwań Bluetooth + brak hardware IEBus = **timing jest zbyt niestabilny**
- Na zimnym starcie (zima, samochód na dworze) drift RC rośnie → jeszcze gorzej
- Tanie MCU (STC15, HT66) mają RC ±5% z fabryki, a po kalibracji ±2% — nadal na granicy
- **Porównaj:** Mockingboard używa ATtiny3216 z **zewnętrznym kwarcem 20MHz** i hardware timer
- **Porównaj:** oryginalne IEBus chipy NEC mają dedykowany **kwarc 6.291 MHz**

Efekt NOE6 vs NOE8 teraz ma pełne wyjaśnienie:
- Box nadaje pakiety (RC timing „prawie" dobry → mniej błędów niż cisza = NOE6)
- Ale timing jest na tyle off, że radio odrzuca ramki (parity/ACK fail = nie rejestruje)

**Ten adapter fizycznie NIE JEST w stanie zapewnić stabilnego timingu IEBus.**
To nie kwestia ustawień ani resetu — to wada konstrukcyjna.

#### Krok 5: Pomiar oscyloskopem (jeśli masz)
```
□ Podłącz probe na BUS+ vs BUS-
□ Włącz radio bez boxa: powinieneś widzieć pakiety od radia co 10s
□ Podłącz box: czy pojawiają się DODATKOWE pakiety?
  TAK → box nadaje, ale radio nie akceptuje (timing/content problem)
  NIE → box jest martwy na magistrali (hardware/firmware dead)
□ Sprawdź timing bitów z boxa: czy ~39µs per bit?
  Za szybki/wolny → timing mismatch = nie zadziała
```

#### Krok 6: Jeśli nic nie pomaga
```
□ Sprzedawca ma obowiązek zwrotu (AliExpress Buyer Protection)
□ Szukaj adaptera od APPS2Car lub Yatour — to marki z lepszą reputacją
□ Alternatywnie: kup adapter FM transmitter (nie wymaga AVC-LAN)
□ Opcja „nuclearowa": ESP32 + firmware (patrz sekcja 5)
```

### Dlaczego u ludzi na Auris/Corolla działa a u Ciebie nie?

1. **Auris E15 (2007+)** i **Corolla E12 (2002-2007)** to **japoński rynek** — 
   firmware radiów z tych generacji jest najlepiej przetestowany przez chińskich producentów
2. **Avensis T25 W58831 to radio EUROPEJSKIE** — inna wersja firmware HU, 
   potencjalnie inne spodziewane komendy
3. **W581xx vs W585xx vs W588xx** — to są różne serie radiów z różnymi chipsetami
4. Chiński producent testuje na **1-2 modelach** i pisze „2003-2011 all compatible"

---

## 4. PROTOKÓŁ AVC-LAN - SZCZEGÓŁY TECHNICZNE

### TO NIE JEST UART!

**AVC-LAN to NIE jest UART/serial.** To zupełnie inny protokół:

| Cecha | UART | AVC-LAN (IEBus) |
|-------|------|------------------|
| Linie | TX + RX (osobne) | BUS+ i BUS- (jedna para różnicowa, współdzielona!) |
| Kierunek | Full duplex | **Half duplex** - wszyscy gadają po tej samej linii |
| Topologia | Punkt-punkt | **Magistrala** (bus) - do 50 urządzeń |
| Arbiteracja | Brak | **CSMA/CD** (jak Ethernet!) |
| Kodowanie | Start/stop bity | **Pulse-width** (szerokość impulsu = 0 lub 1) |
| Prędkość | Konfigurowalna | Stała ~17 kbps (39µs/bit) |
| Napięcie | 3.3V/5V TTL | **Różnicowe** 0-6V (120mV = logical 0) |

BUS+ i BUS- to NIE SĄ TX i RX! To **jedna linia danych** (różnicowa para).
Wszystkie urządzenia nadają i odbierają po tej samej parze przewodów.

### Warstwa fizyczna:
- Bazuje na **IEBus (NEC)** - sygnał różnicowy, jak CAN bus
- Logiczne `1`: różnica napięć < 20mV (bus floating/idle)
- Logiczne `0`: różnica napięć > 120mV (bus driven/active)
- Bus idle = floating (logiczne 1)
- Czas bitu: **~39 µs**
- Bit `0`: 33µs driven + 7µs floating
- Bit `1`: 20µs driven + 20µs floating
- Start bit: 169µs driven + 20µs floating
- Napięcie magistrali: -0.5V do +6.0V
- Terminacja: 120Ω na końcach magistrali
- Rezystory ochronne: 180Ω w serii

### Format ramki:
```
| 1 bit  | Start bit
| 1 bit  | Broadcast(0) / Unicast(1)
| 12 bit | Controller address (nadawca)
| 1 bit  | Parity
| 12 bit | Peripheral address (odbiorca)
| 1 bit  | Parity
| 1 bit  | ACK
| 4 bit  | Control
| 1 bit  | Parity
| 1 bit  | ACK
| 8 bit  | Length (n)
| 1 bit  | Parity
| 1 bit  | ACK
| n × (8 bit data + 1 parity + 1 ACK)
```

### Adresy kluczowe:
- `0x160` = AUDIO H/U (główne radio)
- `0x190` = AUDIO H/U (drugi moduł)
- `0x1FF` = GROUP1 (multicast)
- `0xFFF` = BROADCAST
- `0x240` = CD-CH2
- `0x360` = CD-CH1

### Logical Device IDs:
- `0x01` = Communication Control
- `0x11` = Communication v1
- `0x12` = Communication v2
- `0x25` = Command SW
- `0x31` = Status
- `0x63` = CD Changer

---

## 5. ALTERNATYWA: ESP32 CD CHANGER EMULATOR

Patrz folder `esp32_avclan_cdc/` w tym workspace - kompletny firmware ESP32.

### Potrzebne:
- **ESP32** (nie ESP8266! - za wolny na timing)
- 2x rezystor 10kΩ (pull-up)
- 1x rezystor 100Ω  
- 1x kondensator 100nF
- Opcjonalnie: moduł Bluetooth A2DP

### Podłączenie - PRAKTYCZNIE:

Najprostsze podejście: **podłącz się do kabla od chińskiego boxa**.
Box ma wtyczkę do gniazda CD changera z tyłu radia.
Odetnij chińskiego boxa i użyj jego kabla, albo podłącz się równolegle.

**W wiązce CD changera masz tylko 4 potrzebne kable na dane:**
```
Pin 4:  BUS+   (AVC-LAN data+)  →  do ESP32
Pin 5:  BUS-   (AVC-LAN data-)  →  GND odniesienia
Pin 6:  ACC    (+12V switched)   →  zasilanie ESP32 (przez stabilizator!)
Pin 10: GND    (masa)            →  GND wspólna
```

**Audio (opcjonalne - jeśli chcesz AUX):**
```
Pin 1:  LEFT+   ← wyjście audio z ESP32/BT modułu
Pin 7:  LEFT-   ← GND audio
Pin 3:  RIGHT+  ← wyjście audio
Pin 9:  RIGHT-  ← GND audio
```

**NIE MUSISZ rozbiernć tyłu radia** jeśli chiński box jest już podłączony -
wystarczy podłączyć się do jego wtyczki/kabla.

---

## 6. CZY PROTOKÓŁ AVC-LAN JEST W PEŁNI ROZGRYZIONY?

### Krótka odpowiedź: W 90% TAK, ale z zastrzeżeniami.

### Co jest znane (w pełni):

| Element | Status | Źródło |
|---------|--------|--------|
| **Warstwa fizyczna** (IEBus) | ✅ W pełni udokumentowana | NEC/Renesas datasheet µPD6708, µPD72042B |
| **Format ramki** (start, adres, kontrola, dane, parity, ACK) | ✅ Kompletny | Wikipedia IEBus, Renesas docs |
| **Timing bitów** (Mode 1: ~39µs/bit, ~17kbps) | ✅ Zmierzony i potwierdzony | SLONIU, Mockingboard, Flerchinger paper |
| **Adresy urządzeń** (0x160, 0x190, 0x240, 0x360, 0xFFF) | ✅ Znane | SLONIU, Maciej Grela |
| **Device IDs** (0x01, 0x11, 0x25, 0x31, 0x63) | ✅ Znane | SLONIU, Mockingboard source |
| **Rejestracja CD changera** (PLUG → ACK → Enable → Response) | ✅ Kompletna sekwencja | SLONIU, SigmaObjects, Mockingboard |
| **Status CD** (track, disc, play/pause/ff/rew) | ✅ Format znany | Mockingboard avclandrv.c |
| **Tryb diagnostyczny** (LAN Check mode) | ✅ Procedura i pakiety | Maciej Grela pop.fsck.pl |
| **CSMA/CD arbitracja** | ✅ Algorytm znany | IEBus spec, Renesas docs |

### Co jest częściowo znane:

| Element | Status | Problem |
|---------|--------|---------|
| **Komendy nawigacji** | ⚠️ Częściowe | Tylko japońskie modele z nav |
| **Steering wheel controls** | ⚠️ Różnice między modelami | Adresy CMD_SW znane ale format danych różni się |
| **Wersje protokołu per radio** | ⚠️ Niekompletne | W58xxx seria ma wiele wariantów, nie wszystkie przetestowane |
| **Sekwencje error recovery** | ⚠️ Częściowe | Co robi radio gdy CD changer znika w trakcie pracy |
| **Multi-disc status format** | ⚠️ Warianty | Różne radia oczekują innego formatu (6-disc vs 12-disc) |

### Co NIE jest znane:

| Element | Status | Dlaczego |
|---------|--------|----------|
| **OSI Layer 2 pełna specyfikacja** | ❌ Zamknięta | Renesas udostępnia ją "tylko licencjobiorcom" |
| **Pełna tabela komend per model radia** | ❌ Brak | Nikt nie zrobił systematycznego reverse-engineering wszystkich W5xxxx |
| **Firmware chińskich adapterów** | ❌ Zamknięte | Producenci nie publikują source code |
| **Dokładne różnice EU vs JP vs US firmware** | ❌ Brak danych | Hobbyści głównie testowali na JP/US modelach |

### Główni badacze i źródła:

1. **SLONIU (Marcin)** — softservice.com.pl — **pionier**. Polski programista, zrobił pierwszy
   open-source emulator CD changera na ATmega8 (~2004). Jego praca jest bazą dla WSZYSTKIEGO co istnieje.
   Wikipedia IEBus go cytuje. Legenda sceny.

2. **Maciej Grela** — pop.fsck.pl — udokumentował tryb diagnostyczny, bibliotekę pakietów,
   zrobił testy na Corolli. Bardzo wartościowa dokumentacja praktyczna.

3. **Allen Hill (halleysfifthinc)** — AVCLAN-Mockingboard na GitHub — najnowszy i najlepszy
   kod. ATtiny3216. Czytelny, dobrze skomentowany, aktywny (do 2024). Fork/evolucja pracy SLONIU.

4. **Jeremiah Flerchinger** — paper "AN IN-DEPTH LOOK AT THE TOYOTA AUDIO & VIDEO BUS"
   (elinux.org, 2006) — akademickie opracowanie protokołu. Bardzo szczegółowe.

5. **Louis Frigon (SigmaObjects)** — wczesna implementacja aux input. Strona offline ale
   cytowana na Wikipedia. Bazował na pracy SLONIU.

6. **NEC/Renesas** — oficjalne datasheety µPD6708 i µPD72042B to "złoty standard" warstwy fizycznej.
   Publiczne, ale tylko Layer 1. Layer 2 pod NDA.

### Wniosek: czy da się zbudować działający emulator?

**TAK, absolutnie.** Mockingboard to dowód. Allen Hill ma DZIAŁAJĄCY cd changer emulator
na ATtiny3216, który:
- Rejestruje się poprawnie
- Odpowiada na PING, status, enable
- Emuluje play/pause/track skip
- Działa na Corolli

**Problem z Avensis T25 W58831:** nikt z powyższych badaczy nie testował DOKŁADNIE
tego radia. Testowali głównie: Corolla E120, Prius, Camry (JP/US market).
Różnice mogą być subtelne (inny timing odpowiedzi, inna kolejność komend)
ale wystarczające żeby chiński adapter nie działał.

---

### Źródła:
- https://github.com/halleysfifthinc/AVCLAN-Mockingboard (ATtiny3216, najlepsze źródło protokołu)
- http://softservice.com.pl/corolla/avc/avclan.php (oryginalna dokumentacja SLONIU)
- https://pop.fsck.pl/hardware/toyota-corolla.html (pakiety diagnostyczne i testy)
- https://en.wikipedia.org/wiki/IEBus (specyfikacja IEBus, lista chipów, historia)
- https://elinux.org/images/e/ed/Avc-lan.pdf (Flerchinger paper)
- Renesas: µPD6708 datasheet, µPD72042B datasheet, µPD78098B User's Manual
