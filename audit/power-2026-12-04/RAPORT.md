# Diagnostyka zarządzania energią i trybu nocnego — Phosphor (2026-12-04)

Płytka: Waveshare ESP32-S3-Touch-LCD-3.49, `board_rev: v2 te=18`, firmware `v2.0.3-58-g9e612f6`.
Firmware nie był modyfikowany ani flashowany; ustawienia urządzenia bez zmian.

**Oznaczenia dowodów:**
- **[U]** potwierdzone na urządzeniu lub w logu hosta,
- **[K]** wynika z kodu,
- **[S]** wynika ze schematu lub dokumentacji producenta,
- **[H]** hipoteza, niepotwierdzona.

## 0. Zabezpieczone dane (`audit/power-2026-12-04/`)

| Plik | Zawartość |
|---|---|
| `status.json`, `api_settings.json`, `brightness.json`, `display.json` | Stan o 09:07:16, przed jakimkolwiek resetem (odczyt przez HTTP GET, port USB nie był otwierany) |
| `screen.bin` → `screen.png` | Bufor ramki o 09:07 |
| `kernel-usb.txt` | Zdarzenia USB z logu kernela hosta |
| `coredump-partition.bin` | Partycja coredump (0xFF0000, 64 KiB), odczytana esptoolem po zapisaniu powyższych danych; reset układu był skutkiem odczytu |
| `coredump-decoded.txt` | Wynik dekodowania |

Dodatkowo:
- Partycja `app0` odczytana z flasha jest identyczna bajt w bajt z `build/phosphor.bin` (2026-12-02 23:41). [U]
- Ten obraz zawiera już poprawkę `dd45950` (tablica `{45,60,75,90,100}`), choć `git describe` wskazuje `9e612f6`. [U]
- Analiza statyczna HEAD dotyczy więc dokładnie tego, co działa na płytce.

## 1. Ostatni restart i bateria

### Przyczyna ostatniego restartu: start od zera po podłączeniu USB do płytki bez zasilania

Oś czasu:
- 3.12 20:32: bateria 3,82 V, uptime 75027 s; płytka na USB od 20:31:55. [U: log poprzedniej sesji, kernel]
- 3.12 20:51:20: kabel USB odłączony. [U: kernel]
- 3.12 20:51:35 i 20:53:24: dwa restarty programowe przy teście bez hosta. Od tej chwili płytka pracuje na baterii. [U: audyt]
- 3.12 20:53 – 4.12 08:55: brak jakichkolwiek danych. Firmware nie zapisuje trwale żadnego logu.
- 4.12 08:55:56: kernel wylicza urządzenie 303a:1001 (Phosphor) na porcie 5-4.3. [U]
- 4.12 09:07:16: `uptime_s=679`, `reset:"power"` (`ESP_RST_POWERON`). Start nastąpił więc o 08:55:57, w sekundzie podłączenia kabla. [U]

Wnioski:
- **Ustalone:** układ wystartował od zera (POWERON) w chwili podłączenia USB. Na schemacie V2 VBUS zasila VSYS przez D1 niezależnie od stanu zatrzasku SYS_EN [S]. 3.12 o 20:31:55 podłączenie USB do *działającej* płytki nie zresetowało jej [U]. Oznacza to, że o 08:55 płytka **nie miała zasilania**.
- **Wykluczone jako ostatnia przyczyna:**
  - Watchdog, panic, brownout i restart programowy dałyby inny `reset_reason`, a POWERON nadpisuje poprzedni.
  - Nie da się wykluczyć, że w nocy wcześniej wystąpił panic lub brownout, a dopiero potem zasilanie zanikło.
- **Najbardziej prawdopodobna przyczyna utraty zasilania [H, mocna]:** wyczerpanie baterii. Za tą hipotezą przemawiają:
  - 3,56 → 3,58 → 3,66 V w pierwszych minutach ładowania, czyli szybki wzrost typowy dla głęboko rozładowanego ogniwa;
  - firmware nie ma żadnej ścieżki wyłączenia przy niskim napięciu [K];
  - zatrzask zwalnia tylko przytrzymanie PWR ≥ 3 s (`Touch349Board.cpp:437-441, 856-858`) [K], a w nocy nikt nie dotykał płytki (do potwierdzenia u użytkownika).
- **Mechanizm końcowy: UNVERIFIED.** Mogło to być odcięcie przez układ zabezpieczający ogniwo (HM5411H, próg nieznany), brownout (poziom 7 ≈ 2,44 V [S]) lub zanik zatrzasku. Danych nie ma.
- **Coredump:** obecny, ale niepoprawny: pole SHA256 na końcu jest skasowane (`FF…`), więc zapis został przerwany. Nie da się go przypisać do daty ani wersji. Audyt z 2.12 opisuje uszkodzony dump z pętli restartów, prawdopodobnie ten sam. Nie stanowi dowodu nocnego panic.
- **Brakujące dane i sposób ich pozyskania:**
  - trwały dziennik zdarzeń zasilania (punkt 9, poprawka F3);
  - pojemność ogniwa;
  - pomiar prądu.

### 0% naładowania

- Bufor ramki o 09:07 pokazuje **8%** z ikoną ładowania [U]. Krzywa w `adc_bsp.cpp:48-51` daje dla 3,56 V wartość 7,6% → 8% [K, test hosta].
- Wartość 0% wyświetla się dla napięcia ≤ 3,30 V albo przy nieudanym odczycie ADC (`Touch349Ui.cpp:88` pokazuje `max(batt_pct,0)`) [K].
- **[H]** 0% widziane przez użytkownika to najpewniej pierwsze minuty po podłączeniu, gdy napięcie głęboko rozładowanego ogniwa było ≤ 3,30 V. Nie mam odczytu z tamtej chwili.
- **Tor pomiaru:**
  - Dzielnik 200k/100k = 3,0 jest zgodny ze schematem V2 (GPIO4, ADC1_CH3) [S, K].
  - Kalibracja curve fitting, średnia z 8 próbek, EMA α = 0,1 co 5 s [K].
  - Błąd systematyczny: krzywa opisuje napięcie spoczynkowe, a mierzone jest napięcie pod obciążeniem (podświetlenie, Wi-Fi) lub w trakcie ładowania. Procent jest więc zaniżony w pracy i zawyżony przy ładowaniu (P3) [K].

### Czy urządzenie spało tej nocy

**UNVERIFIED.** Nie ma żadnego trwałego zapisu.

Pośrednio [H]:
- 3.12 w dzień, 11,6 h pracy z ekranem na baterii, napięcie spadło z ~4,1 do 3,82 V. W nocy, w ≤ 12 h, z 3,82 V do odcięcia.
- Tempo zużycia jest więc zbliżone do pracy dziennej. To spójne z hipotezą B1 (podświetlenie świeci podczas „snu”) lub z tym, że sen w ogóle się nie włączył (B4, B5), ale tego nie dowodzi.

Jedyny potwierdzony cykl snu to test 3.12, 20:36–20:44 (`night=4`, `sleep=2`): zasnęła, obudziła się sama timerem, bez restartu [U, audyt]. Niezamierzone wybudzenia i pętle: brak danych.

## 2. Jak działa obecnie (Power Manager)

Nie ma osobnego Power Managera. Logika jest rozproszona w trzech miejscach:
- `Touch349Board::sleepIfDue()` (`Touch349Board.cpp:722-783`), wołana z `loop()` w `main.cpp:136` co ≤ 50 ms, z trzymanym mutexem HTTP;
- `Gadget_MaySleep()` (`Gadget.cpp:1531-1539`);
- `dimTick` (`Gadget.cpp:1018-1060`).

Ważne fakty:
- `CONFIG_PM_ENABLE` jest wyłączone [K]. Oznacza to:
  - brak automatic light sleep;
  - brak DFS: CPU stale na 240 MHz;
  - brak tickless idle i brak jakichkolwiek PM locks (`ESP_PM_NO_LIGHT_SLEEP` nie występuje);
  - `CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP` nie ma efektu, bo retencja CPU konfiguruje się tylko przez `esp_pm_configure`.
- **Okno nocne:** `night=2` to preset **23:00–07:00** (`Settings.cpp:310`), nie 22:00. Pola `night_from`/`night_to` działają tylko przy `night=4` [K].
- **Warunki wejścia w sen:**
  - płytka V2 z przerwaniem z ekspandera;
  - 60 s bez dotyku lub przycisku;
  - przy `sleep=1` brak „ładowania” i brak hosta USB;
  - `Gadget_MaySleep`: okno nocne, brak alarmu w ciągu 2 min, brak timera, `Radio_On()` = false, brak sesji nauki.
- **Sekwencja wejścia:**
  1. animacja zwinięcia;
  2. PWM podświetlenia na „ciemno” (duty 256, aktywne niskie);
  3. IMU: CTRL7 = 0;
  4. `esp_wifi_disconnect` + `esp_wifi_stop`;
  5. wake GPIO (niski poziom) na GPIO8 (INT ekspandera), GPIO0 (BOOT) i GPIO16 (PWR);
  6. timer 30 s;
  7. pętla `esp_light_sleep_start()`.
- **W pętli:**
  - wybudzenie timerem → ponowne sprawdzenie `Gadget_MaySleep`;
  - wybudzenie GPIO → jeśli to dotyk lub przycisk, wyjście; w przeciwnym razie `continue`.
- **Wyjście:**
  1. Wi-Fi start i reconnect;
  2. IMU on;
  3. `setDisplayOn(true)`;
  4. narastanie jasności 0 → min(dim, brightness) = 45%.

## 3. Wymagania: status

Stan **przed** poprawkami (firmware `9e612f6`). Stan po poprawkach: §12.

| # | Wymaganie | Status | Dowód |
|---|---|---|---|
| 2.1 | Podświetlenie całkowicie wyłączone w nocy | **FAIL** (statycznie, do potwierdzenia wzrokiem) | B1: w light sleep GPIO42 jest odizolowany [K+S]. BL_EN zostaje wysoko |
| 2.2 | Panel LCD w sprzętowym uśpieniu | **FAIL** | Brak SLPIN/DISPOFF w kodzie [K] |
| 2.3 | Rzeczywisty light sleep | **PARTIAL** | Explicit light sleep działa (test 3.12 [U]). CPU nie jest wyłączany, panel, dotyk, kodek i boost podświetlenia pozostają aktywne |
| 2.4 | Zachowanie kontekstu, UI i zadań | **PASS** | Light sleep zachowuje RAM; 3.12 uptime ciągły, `reset: software` [U] |
| 2.5 | Usypianie zbędnych peryferiów | **PARTIAL** | Wi-Fi i IMU tak; ES8311/I2S, AXS15231B, AP3032 nie [K] |
| 2.6 | Wybudzenie dotykiem | **UNVERIFIED** | Tor TP_INT → TCA9554 EXIO0 → /INT → GPIO8 istnieje na V2 [S], kod go używa [K]. Brak testu na płytce. Po wprowadzeniu SLPIN status nieznany (datasheet milczy) |
| 2.7 | Wybudzenie przyciskiem POWER | **UNVERIFIED** (sprzętowo możliwe) | GPIO16 (SYS_OUT), pull-up 10k [S] |
| 2.8 | Wybudzenie przyciskiem BOOT | **UNVERIFIED** (sprzętowo możliwe) | GPIO0, 10k + 100 nF [S]. Pin strappingowy, bezpieczny w light sleep |
| 2.9 | Wybudzenie timerem na koniec nocy | **PASS** (1 cykl) | Test 3.12: obudzenie o 20:44 [U]. Opóźnienie ≤ 30 s [K] |
| 2.10 | Wznowienie bez restartu | **PASS** (1 cykl, timer) | [U] |
| 2.11 | Przywrócenie peryferiów i Wi-Fi | **PASS** (kod), UNVERIFIED (wiele cykli) | `Wifi.cpp:43, 119-125`, mDNS/SNTP bez ponownej inicjalizacji [K] |
| 2.12 | Wybudzenie panelu | **N/A → FAIL** razem z 2.2 | Panel nigdy nie zasypia |
| 2.13 | Dokładnie 45%, bez rozbłysku | **PARTIAL** | Wybudzenie ręczne: narastanie 0 → 45% [K]. Jeśli B1 się potwierdzi, „rozbłysk” trwa cały czas snu. Koniec nocy przy jasności dziennej > 45%: krótki skok 45 → dzień → 0 → narastanie (P3) |
| 2.14 | Czas do gotowości UI | **UNVERIFIED** | Brak pomiaru |
| 2.15 | Ponowny sen po bezczynności | **PASS** (kod), UNVERIFIED (płytka) | `last_input_ms_` zmieniają tylko dotyk, przyciski i wyjście ze snu (`:771, :848, :926`) [K] |
| 2.16 | Powrót do jasności dziennej | **PASS** (kod) | `dimTick` → `setDim(-1)` [K] |
| 3.x | Brak PM locks blokujących sen | **PASS** (nie dotyczy) | PM wyłączone |
| 3.x | Brak wycieków przy wielu cyklach | **PASS** (kod), UNVERIFIED (płytka) | Brak alokacji i tworzenia zadań w ścieżce snu [K] |
| 5.x | Timeout nieresetowany przez telemetrię lub sieć | **PASS** | j.w. |
| 6 | Ochrona baterii przy krytycznym poziomie | **FAIL** | Brak jakiejkolwiek obsługi [K] |
| 7 | Pomiary prądu | **UNVERIFIED** | Brak aparatury |

## 4. Błędy (root cause)

**B1 · P1 · Podświetlenie prawdopodobnie świeci podczas light sleep [K+S; brak obserwacji].**
- `CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND=y`: IDF 6.1 przy starcie izoluje wszystkie GPIO na czas snu: wejście i wyjście wyłączone, bez podciągania (`sleep_gpio.c:391-411`).
- Sterownik LEDC wyłącza tę izolację dla swojego pinu tylko w `LEDC_SLEEP_MODE_KEEP_ALIVE` (`ledc.c:989-1000`). Firmware używa domyślnego trybu (`Touch349Board.cpp:328-347`).
- W light sleep GPIO42 (LCD_BL) pływa. Według schematu LCD_BL steruje węzłem FB przetwornicy AP3032 przez R52 10k + R49 39k z C73 100 nF.
- „Ciemno” to stan wysoki, który wstrzykuje prąd do FB. Po odcięciu C73 rozładowuje się w ~5 ms. FB reguluje wtedy tylko przez R50 = 27 Ω, a BL_EN (EXIO1) pozostaje wysoko.
- Skutek: diody świecą prądem bliskim pełnej jasności przez cały czas snu, a co 30 s na krótko gasną (pętla timera).
- To spójne z nocnym zużyciem zbliżonym do dziennego, ale niezweryfikowane. Test: spojrzeć na ekran w ciemności po zaśnięciu.

**B2 · P1 · Panel i dotyk nigdy nie są usypiane [K].**
- `setDisplayOn(false)` zmienia tylko PWM (`:415-433`); brak 0x28/0x10. AXS15231B skanuje dalej, GRAM jest odświeżany.
- Ograniczenie: datasheet AXS15231B nie mówi, czy SLPIN zatrzymuje część dotykową i czy w trybie „Monitor” generuje INT [S]. Wymaga testu na płytce przed decyzją.

**B3 · P1 · Brak ochrony przed głębokim rozładowaniem [K].**
- Pętla snu nie mierzy napięcia, a w czasie pracy nie ma progu wyłączenia. Ogniwo kończy na odcięciu przez zabezpieczenie lub brownout.
- Prawdopodobna ścieżka zdarzenia z tej nocy.

**B4 · P2 · Fałszywe „ładowanie” blokuje sen przy `sleep=1` [K, test hosta; nie wystąpiło na pewno tej nocy].**
- `charging` ustawia się przy wzroście ≥ 20 mV w 2 min lub przy ≥ 4,18 V, a kasuje tylko przy spadku ≥ 20 mV w jednym oknie (`adc_bsp.cpp:96-103`).
- Odciążenie ogniwa, np. wyłączenie radia, potrafi ustawić flagę na całą noc.
- Tej nocy mało prawdopodobne: restart o 20:53 wyzerował flagę, a w oknie nocnym jasność nie zmienia się (45 → 45).

**B5 · P2 · `Radio_On()` zostaje true po trwałej awarii strumienia [K].**
- `Radio.cpp:601-603` ustawia `Failed`, ale nie zmienia `want_on`, a `Gadget_MaySleep` czyta `want_on` (`:729`).
- Radio włączone wieczorem, które straciło strumień, blokuje sen przez całą noc.

**B6 · P2 · Pętla snu nie sprawdza ponownie warunków po „obcym” wybudzeniu GPIO [K].**
- `continue` (`:756`) pomija `Gadget_MaySleep`, a timer odlicza od nowa. Cykliczne zbocze ekspandera z okresem < 30 s (RTC, IMU) przesunęłoby koniec nocy i alarm.
- Przy błędzie I2C w `clearExpanderIrq` linia INT zostaje niska, co daje busy-loop na 240 MHz z karmionym watchdogiem.

**B7 · P2 · Brak trwałej diagnostyki [K].**
- Nie zapisuje się licznik snów, czas snu, liczba wybudzeń ani ostatnie napięcie. Z tego powodu §1 nie daje jednoznacznej odpowiedzi.

**B8 · P2 · Brak strefy czasowej z DST [K].** Strefa to stały offset z API pogody (`Settings.cpp:349-363`). Po zmianie czasu okno nocne jest przesunięte o 1 h do najbliższego pobrania pogody, a w czasie snu Wi-Fi jest wyłączone.

**B9 · P3** Kodek ES8311 i I2S pozostają aktywne (pobór nieznany) [K].

**B10 · P3** Błąd odczytu RTC daje 2000-01-01 00:00, co mieści się w oknie nocnym. Brak bramki poprawności czasu w `Gadget_MaySleep` [K].

**B11 · P3** Ładowarka podłączona w trakcie snu jest ignorowana do końca nocy, bo pętla nie sprawdza USB ani napięcia [K].

**B12 · P3** Okno wyścigu: transakcja I2C innego zadania (np. `amp(false)` radia) między `clearExpanderIrq` a `esp_light_sleep_start` [H].

**B13 · P3** `/display on` w nocy nie resetuje bezczynności, więc płytka zasypia przy następnym przebiegu pętli [K].

**Uwaga do dokumentacji:** audyt (§8, 3.12) podaje wersję `dd45950`, a płytka raportuje `9e612f6`. Obraz zawiera zmianę z `dd45950` [U]. `build.sh` nie dodaje `--dirty` do `git describe`.

## 5. Ograniczenia sprzętowe (V2) [S]

| Sygnał | Pin | Wybudzenie z light sleep |
|---|---|---|
| TP_INT | Tylko przez TCA9554 EXIO0 → /INT → GPIO8, zatrzaskiwany do odczytu portu | Warunkowe |
| PWR (SYS_OUT) | GPIO16, aktywne niskie. Klawisz jednocześnie załącza zasilanie z baterii (Q2) | Tak |
| BOOT | GPIO0, pin strappingowy | Tak; download mode tylko przy resecie z wciśniętym przyciskiem |
| Timer | RTC timer (RC slow clock) | Tak |
| Status ładowania | Brak sygnału do MCU (STAT → tylko LED1). Ładowanie da się jedynie wywnioskować z napięcia | — |

Inne ograniczenia:
- **Zatrzask SYS_EN (EXIO6):** firmware może całkowicie odłączyć baterię. Ponowne włączenie: przycisk PWR albo podłączenie USB.
- **Obciążenia stałe:**
  - na 3V3 (bez wyłącznika): AXS15231B, QMI8658, PCF85063, TCA9554, ES8311, ES7210, flash, PSRAM, buck MP1605 (Iq 11 µA);
  - na VSYS: AP3032 (Iq 4 mA przy włączonym BL_EN wg datasheetu);
  - dzielnik baterii ~14 µA, także przy wyłączonej płytce.
- Brak opublikowanych prądów snu dla tej płytki. Wartości katalogowe ESP32-S3 nie opisują poboru całej płytki.

## 6. Źródła nadmiernego poboru w nocy (ranking hipotez, bez pomiarów)

1. Podświetlenie świecące w light sleep (B1), potencjalnie dziesiątki mA.
2. Brak snu w ogóle (B4, B5, dotyk wciąż wykrywany): 240 MHz, Wi-Fi, ekran 45%, pełna klatka co 1 s.
3. AP3032 włączony (~4 mA), panel i dotyk aktywne (B2).
4. ES8311 i I2S (B9).
5. Wybudzenia co 30 s, z odczytem I2C, zwiększają średni pobór nieznacznie.

## 7. Deep sleep jako tryb awaryjny: rekomendacja

Deep sleep **nie jest uzasadniony** jako ochrona baterii na tej płytce:
- Szyna 3V3 i wszystkie układy na niej nadal byłyby zasilane, podobnie AP3032 (o ile BL_EN nie jest niski). Zysk względem poprawionego light sleep sprowadza się więc do różnicy samego SoC, której nie da się ocenić bez pomiaru.
- Lepszym rozwiązaniem jest **zwolnienie zatrzasku SYS_EN** [S]:
  - bateria zostaje odłączona przez Q2; zostaje dzielnik ~14 µA i zabezpieczenie ogniwa;
  - ponowne włączenie: PWR albo podłączenie USB, które zasila płytkę przez D1;
  - nie ma ryzyka pętli restartów, bo bez USB i bez naciśnięcia PWR płytka nie wystartuje.
- Warunki bezpieczeństwa:
  - próg np. 3,40 V pod małym obciążeniem, potwierdzony kilkoma kolejnymi pomiarami;
  - nigdy przy podłączonym hoście USB;
  - przed wyłączeniem zapis stanu do NVS (ustawienia już są w NVS; dodać znacznik „low-battery off” do dziennika);
  - po starcie przy napięciu < progu + histereza: komunikat i ponowne wyłączenie tylko na baterii.
- Próg wymaga pomiaru krzywej ogniwa użytkownika.

## 8. Docelowa architektura

Jeden moduł `Power` (stan + przejścia), wołany z `loop()`.

**Stany:**
- `Active`;
- `NightDim`;
- `NightSleep` (light sleep w krokach);
- `WakeByHand` (aktywny do bezczynności);
- `CriticalOff` (zwolnienie zatrzasku).

**Wejście w `NightSleep`:**
1. fade do 0;
2. LEDC duty „ciemno”;
3. **BL_EN = 0** (AP3032 w shutdown), dodatkowo GPIO42 w stanie wysokim w czasie snu (`gpio_sleep_sel_dis` + `gpio_hold_en` albo LEDC `KEEP_ALIVE`);
4. **0x28 + 0x10 do panelu** (o ile test T3 potwierdzi działanie dotyku, inaczej tylko DISPOFF);
5. IMU off, kodek w standby, wzmacniacz off;
6. Wi-Fi stop;
7. wake: GPIO8, GPIO0, GPIO16 + timer.

**W pętli:**
- po każdym wybudzeniu: MaySleep, napięcie baterii co N kroków (próg krytyczny), host USB;
- ograniczenie liczby kolejnych „obcych” wybudzeń GPIO.

**Wybudzenie:**
1. 0x11 (+120 ms) i 0x29;
2. pierwsza klatka do GRAM;
3. BL_EN = 1 przy duty „ciemno”;
4. narastanie do dokładnie `max(45, dim)`;
5. Wi-Fi w tle (UI nie czeka na sieć).

**Pozostałe elementy:**
- Dziennik zasilania: pierścień w RTC_NOINIT + kopia do NVS przy rzadkich zdarzeniach (wejście w sen, wybudzenie i jego przyczyna, napięcie, `reset_reason`, krytyczne wyłączenie). Pole `power_log` w `/status`.
- „Ładowanie”: decyzja o śnie przy `sleep=1` oparta tylko na obecności hosta USB i pewnym progu ≥ 4,18 V, nie na trendzie.
- Strefa czasowa: POSIX `CET-1CEST,M3.5.0,M10.5.0/3` (lub ustawienie użytkownika) zamiast stałego offsetu.
- PM (`CONFIG_PM_ENABLE` + auto light sleep): **nie teraz**. Explicit light sleep z wyłączonym Wi-Fi jest właściwym wyborem dla snu nocnego. Auto light sleep wymagałby locków wokół SPI (LCD), I2S i I2C, a jego zysk dotyczy dnia, nie nocy. Do rozważenia osobno po pomiarach.

## 9. Plan poprawek (priorytet) i kryteria akceptacji

| ID | Poprawka | Kryterium akceptacji |
|---|---|---|
| **F0** | *Najpierw test, bez zmian w kodzie:* obserwacja ekranu w ciemności podczas snu (potwierdzenie B1) | Zdjęcie lub obserwacja: podświetlenie świeci lub nie; co 30 s krótkie mrugnięcie |
| **F1** | Podświetlenie: BL_EN = 0 i GPIO42 utrzymany wysoko w czasie snu; kolejność przy wybudzeniu jak w §8 | Brak światła w czasie snu (oko, kamera). Po wybudzeniu `/brightness` = 45, bez rozbłysku (nagranie 240 fps lub fotodioda). Prąd snu niższy o wartość zmierzoną w T6 |
| **F2** | Trwały dziennik zasilania (B7) | Po nocy `/status` pokazuje liczbę i czas snów, przyczyny wybudzeń i ostatnie napięcie. Wpis przetrwa reset programowy i panic, a NVS — także zanik zasilania |
| **F3** | Ochrona baterii: zwolnienie SYS_EN przy krytycznym napięciu (B3), z pomiarem w pętli snu | Na zasilaczu laboratoryjnym obniżanym do progu płytka odłącza się raz, bez pętli. USB ją włącza. Wpis w dzienniku |
| **F4** | `Radio_On` = rzeczywiste odtwarzanie lub `Failed` nie blokuje snu (B5); „ładowanie” nie blokuje snu bez hosta USB (B4) | Test hosta dla `adc_bsp` na profilach napięcia. Na płytce: radio z nieosiągalnym URL-em przed oknem nocnym, potem sen w ≤ sleep_after + 30 s |
| **F5** | Pętla snu: MaySleep po każdym wybudzeniu, limit „obcych” wybudzeń, obsługa błędu I2C, sprawdzenie USB (B6, B11) | Symulowane zbocze EXIO co 10 s nie przesuwa końca nocy o więcej niż 30 s |
| **F6** | Panel SLPIN/SLPOUT (B2), zależnie od T3 | Dotyk budzi płytkę po SLPIN (≥ 20/20 prób), inaczej tylko DISPOFF. Obraz po wybudzeniu poprawny |
| **F7** | Strefa POSIX z DST (B8); bramka poprawności czasu (B10) | Testy hosta: przejścia 29.03 i 25.10 w oknie 23:00–07:00. RTC = 2000 → brak snu |
| **F8** | Kodek ES8311 w standby na czas snu (B9) | Różnica prądu w T6; radio działa po wybudzeniu |
| **F9** | P3: rozbłysk przy końcu nocy, `/display`, wyścig I2C | Testy jak w T5 i T7 |

Kolejność: F0 → F2 → F1 → F3 → F4 → F5 → F6 → F7 → F8 → F9. F2 przed F1, żeby kolejna noc dała dane porównawcze.

## 10. Testy regresyjne i sprzętowe

**Host (CI):**
- okno nocne (północ, start == koniec, tryby 1–4);
- przejścia DST;
- logika `charging` na nagranych profilach napięcia;
- `Gadget_MaySleep` (alarm, radio `Failed`);
- próg krytyczny z histerezą.

**Płytka**, z oknem `night=4` ustawionym na najbliższe minuty i przywróceniem ustawień po teście:

| ID | Test | Wymaga |
|---|---|---|
| T1 | Wejście w sen po 60 s; log `night, on battery` | Bateria, bez hosta (log przez dziennik F2) |
| T2 | Wybudzenie: dotyk, PWR, BOOT, timer, po 20 razy. Czas do pierwszej klatki i do 45% | Osoba, kamera |
| T3 | Dotyk po SLPIN | Osoba |
| T4 | 100 cykli sen/wybudzenie: heap i PSRAM bez trendu, brak restartu, Wi-Fi wraca | Skrypt HTTP + osoba lub przekaźnik na przycisku |
| T5 | Koniec okna: wybudzenie ≤ 30 s, jasność dzienna, przy jasności 100% bez skoku | — |
| T6 | Prąd z baterii (miernik w linii ogniwa): praca 100%, praca 45%, podświetlenie wyłączone, panel uśpiony, light sleep przed i po F1, wyłączenie zatrzaskiem | Miernik prądu (np. Power Profiler, multimetr z rejestracją) |
| T7 | Przytrzymany przycisk i palec na ekranie, podłączenie i odłączenie ładowarki w czasie snu, restart w oknie nocnym, alarm w oknie | Osoba |

**Energia na 8 h nocy:** E = I_sleep × 8 h + (liczba wybudzeń × czas aktywny × I_active). Bez T6 nie podaję liczby; żadna wartość prądu nie została zmierzona.

## 11. Co wykonano i czego nie

**Wykonano:**
- odczyt stanu przez HTTP;
- log kernela hosta;
- odczyt partycji coredump i `app0` przez USB (2 resety układu, płytka wróciła do sieci);
- analiza kodu w trzech niezależnych obszarach (architektura snu, sprzęt, harmonogram i bateria);
- weryfikacja kluczowych ustaleń: okno `night=2`, brak SLPIN, `Radio_On`, izolacja GPIO w IDF 6.1 i LEDC, schemat podświetlenia i zatrzasku.

**Nie wykonano:**
- testów wybudzania i snu na płytce (wymagają osoby lub zmiany ustawień nocnych);
- pomiarów prądu (brak aparatury);
- obserwacji podświetlenia w czasie snu.

## 12. Wdrożenie poprawek (gałąź `fix/power-night-sleep`, 2026-12-04)

Oznaczenia dowodów jak wyżej, plus:
- [T] test hosta w CI (`.github/workflows/build.yml`, krok „Host tests”, uruchomiony lokalnie: wszystkie przechodzą);
- [L] wpis w dzienniku zasilania odczytany z płytki przez `GET /power`;
- [O] obserwacja użytkownika.

Firmware na płytce po testach: `v2.0.3-68-g8d9c393` z poprawkami z `915055f` i `6e2089e` (wtedy jeszcze niezacommitowanymi; zbudowany z tego samego drzewa), `v2 te=18`. Ustawienia przywrócone z `f0/settings-backup.txt`; jedyna różnica to nowy, pusty klucz `tz=`.

### 12.1 Commity

| Commit | Zakres | Błędy |
|---|---|---|
| `650fa00` | `Radio_Active()` (rzeczywisty stan) obok `Radio_On()` (zamiar). Automatyczne ponowne łączenie bez zmian | B5 |
| `469897a` | `ChargeTrend.h`: ładowanie z trendu bez zatrzasku. `Adc_LoadStep()` po odcięciu obciążenia przez firmware | B4 |
| `1fc6095` | `TimeZone.h`: reguły POSIX z nazwy strefy, RTC przestawiany przy zmianie offsetu (`rlcd/rtc_off`), klucz `tz=` | B8 |
| `86be22f` | `PowerLog.h`: pierścień 40 × 20 B w NVS (`plog`), jeden atomowy zapis na zdarzenie | B7 |
| `10bd256` | `BatteryGuard.h`: decyzja o odcięciu (progi, potwierdzenie, histereza, zasilanie zewnętrzne) | B3 |
| `136997a` | `NightPolicy.h`: decyzja o śnie i długość kroku do najbliższego zdarzenia zegara | B6, B10, B5 (sen) |
| `259076c` | `Touch349Power.cpp`: jeden Power Manager (ekran, BL_EN, sen nocny, odcięcie, dziennik, `battsim`) | B1, B11, B12, B13, B3 |
| `8d9c393` | `battsim` na `/cmd` wymaga nagłówka `X-Phosphor` (CSRF, polecenie może wyłączyć płytkę) | — |
| `915055f` | `GET /power`: dziennik poza `/status` (bufor 960 B obcinał JSON) | — |
| `6e2089e` | Panel nie jest usypiany; ekran „wyłączony” = BL_EN off + GPIO42 nisko. Log progu faktycznie przekroczonego | B2 (zmiana decyzji), B1 |

Dwie informacje z opisu `259076c` są nieaktualne: panel nie dostaje już DISPOFF/SLPIN (`6e2089e`), a dziennik jest pod `GET /power`, nie w `/status` (`915055f`).

Zmiany interfejsów i formatów:
- nowy endpoint `GET /power`;
- nowe polecenie `battsim` na `POST /cmd`, wymaga nagłówka `X-Phosphor`;
- nowy klucz ustawień `tz` (pusty domyślnie; stare konfiguracje ładują się bez zmian; przyjmuje tylko łańcuch POSIX z cyfrą, nazwy stref są odrzucane, bo biblioteka C nie ma bazy stref);
- nowe klucze NVS: przestrzeń `plog` (dziennik), `rlcd/rtc_off`, znacznik odcięcia baterii.

### 12.2 Status błędów

| Błąd | Status | Dowód |
|---|---|---|
| B1 podświetlenie w śnie | **PASS** | [O] „całkowicie ciemno”, bez poświaty i obrazu, w kolejnych snach. BL_EN = 0, GPIO42 nisko (`6e2089e`) |
| B2 panel nieuśpiony | **Świadomie nie naprawiony** | Na płytce [O+L]: po SLPIN dotyk nie generuje przerwania (18 min stukania, 0 zboczy); po DISPOFF jeden nieaktualny raport ~1 s później (fałszywe wybudzenie „Touch”), potem cisza. Wymóg „nie usypiaj dotyku tak, by nie mógł budzić” wyklucza oba polecenia. Pobór panelu w trybie aktywnym niezmierzony |
| B3 brak ochrony baterii | **PARTIAL** | [T] `battery_guard`. [L] `battsim` na baterii: BatteryLow 11:28:37 przy 3250 mV (próg 3300 na czuwaniu), CutOff 11:28:47, płytka wyłączona [O]. Start z USB: Boot z flagą „po odcięciu”, bez pętli [L+O]. Niezweryfikowane: komunikat na ekranie (nikt nie patrzył), ścieżka „zasilanie zewnętrzne bez hosta USB” (ładowarka sieciowa), odmowa przy podłączonym hoście na płytce, prawdziwe rozładowanie (świadomie nie testowane) |
| B4 fałszywe „ładowanie” | **PASS (host)**, płytka UNVERIFIED | [T] `charge_trend`: 22 profile, 0 błędów; stara reguła oblewa 6 z 18. Wykrycie ładowania na prawdziwej ładowarce nietestowane |
| B5 `Radio_On` po awarii | **PASS (kod + host)**, płytka UNVERIFIED | [T] `night_policy` (radio, które nie gra, nie blokuje snu). Test z nieosiągalnym URL-em na płytce niewykonany |
| B6 obce wybudzenia | **PASS (host)**, płytka częściowo | [T] pętla z zakłóceniami co 0/7/10/29 s kończy noc dokładnie o 07:00:00 (06:28 z alarmem). [L] SleepExit z licznikiem obcych wybudzeń = 0 |
| B7 brak diagnostyki | **PASS** | [T] `power_log`. [L] 40 rekordów przetrwało restarty programowe, OTA i odcięcie zasilania |
| B8 brak DST | **PASS (host)**, płytka UNVERIFIED | [T] `timezone`. [L] strefa z API zapisana jako `<+01>-1<+02>,M3.5.0/2,M10.5.0/3`. Przestawienie RTC przy zmianie czasu na płytce nietestowane |
| B9 kodek ES8311 | **Odłożone** | Bez pomiaru prądu (T6) zysk nieznany |
| B10 RTC = 2000 | **PASS (host)** | [T] `night_policy`: niepewny czas odmawia snu |
| B11 ładowarka w czasie snu | **PASS (kod)**, płytka UNVERIFIED | Po każdym wybudzeniu: ponowny odczyt hosta USB i ładowania |
| B12 wyścig I2C | **PASS (kod)**, UNVERIFIED | Mutex ekspandera trzymany od skasowania przerwania do wybudzenia. Wyścig nie był odtworzony przed poprawką |
| B13 `/display on` w nocy | **PASS (kod)**, płytka UNVERIFIED | `setDisplayOn(true)` resetuje licznik bezczynności |

### 12.3 Wymagania po poprawkach

| # | Wymaganie | Status | Dowód |
|---|---|---|---|
| 2.1 | Podświetlenie całkowicie wyłączone | **PASS** | [O] w ciemności, kilka cykli |
| 2.2 / 2.12 | Panel w sprzętowym uśpieniu | **Nie dotyczy (decyzja)** | Wykluczone przez wymóg wybudzania dotykiem, B2 powyżej |
| 2.3 | Rzeczywisty light sleep | **PASS** | [L] SleepEnter/SleepExit z czasem snu (np. 143 s, 4 kroki timera), uptime ciągły |
| 2.5 | Usypianie zbędnych peryferiów | **PARTIAL** | Wi-Fi, IMU, AP3032 tak; panel nie (decyzja), ES8311 nie (B9) |
| 2.6 | Wybudzenie dotykiem | **PASS (pojedyncze próby)** | [O+L] cause=1, 0 obcych. Kryterium 20/20 niewykonane |
| 2.7 | Wybudzenie PWR | **PASS (pojedyncze próby)** | [O+L] cause=2 |
| 2.8 | Wybudzenie BOOT | **PASS (pojedyncze próby)** | [O] wybudza bez zmiany poziomu jasności |
| 2.9 | Wybudzenie na koniec nocy | **PASS (host)**, płytka UNVERIFIED | [T] dokładna godzina. Pełna noc na płytce nie przeszła |
| 2.13 | 45% bez rozbłysku | **PARTIAL** | [U] `brightness=45 dim=45`, [O] bez widocznego rozbłysku. Nagrania 240 fps / fotodiody brak |
| 2.14 | Czas do gotowości UI | **UNVERIFIED** | Brak pomiaru |
| 2.15 | Ponowny sen | **PASS** | [L] ponowny SleepEnter ~30 s po wybudzeniu (`sleep_after` testowe) |
| — | Alarm w czasie snu | **PASS (host)**, płytka UNVERIFIED | [T] wybudzenie 06:28 przy alarmie 06:30 |
| 6 | Ochrona baterii | **PARTIAL** | B3 powyżej |
| 7 | Pomiary prądu | **UNVERIFIED** | Brak aparatury (T6) |

### 12.4 Nowe ustalenia z testów na płytce

1. **AXS15231B: dotyk nie budzi po SLPIN ani po DISPOFF** [O+L]. Dlatego panel nie jest usypiany (B2).
2. **Odwrócona funkcja w sterowniku producenta** [K]: `ExternLib/axs15231b/esp_lcd_axs15231b.c` podpina `disp_on_off` pod `panel_axs15231b_disp_off(panel, bool off)`, więc `esp_lcd_panel_disp_on_off(panel, true)` wysyła DISPOFF. Kod producenta nie był zmieniany; firmware nie woła już tej funkcji.
3. **Panel bez klatek → błędne rozpoznanie V1** [U]: po DISPOFF panel przestał generować TE. `detectRevision()` uznał płytkę za V1 (`v1 te=0`): ciemny ekran, brak przerwania dotyku, brak snu nocnego. Restart programowy i OTA nie pomagają; pomaga tylko odłączenie zasilania. Rozpoznanie rewizji po TE jest wrażliwe na stan panelu (otwarte, bez poprawki).
4. **Bufor `/status` ma 960 B** [K+U]: dziennik obcinał JSON, dlatego ma osobny endpoint.
5. **Start z baterii wymaga przytrzymania PWR ~2 s** [O]: krótkie naciśnięcie nie wystarcza. Zachowanie sprzętowo-startowe niezmienione przez te poprawki.
6. **Otwarcie `/dev/ttyACM0` resetuje płytkę** [U] (`last reset: usb`). Do diagnostyki używać HTTP i `/power`.
7. **OTA przy krótkim `sleep_after` nie dochodzi**, bo płytka zasypia; przed flashowaniem ustawić dłuższy czas.

### 12.5 Otwarte i nietestowane

Testy na płytce do wykonania (żaden z nich nie ma statusu PASS):
- **Odcięcie przy ładowarce sieciowej bez hosta USB.** Zasilić z ładowarki, `battsim` z nagłówkiem `X-Phosphor`. Oczekiwane: płytka dalej działa ~2 s po zwolnieniu zatrzasku, wpis CutOffSkipped, brak kolejnej próby przez 30 min.
- **Odmowa odcięcia przy hoście USB.** Oczekiwane: brak CutOff.
- **Komunikat „BATTERY EMPTY” na ekranie przed odcięciem.** Patrzeć na ekran podczas `battsim` na baterii.
- **Wykrycie ładowania na prawdziwej ładowarce.** Wpis ChargeOn w ciągu ~10 min od podłączenia przy napięciu < 4,18 V.
- **Pełna noc** (T1/T5): wpisy NightStart/NightEnd, wybudzenie o godzinie końca ±30 s, jasność dzienna po końcu.
- **Alarm w oknie nocnym.**
- **Zmiana czasu na RTC.** Przestawić datę na 29.03 lub 25.10 przed 02:00 i obserwować przesunięcie RTC.
- **Radio z nieosiągalnym URL-em przed nocą** (F4).
- **T2 po 20 prób na każde wejście, T4 (100 cykli), T6 (prąd).**

Pozostałe uwagi z przeglądu kodu (niski priorytet, nie poprawione):
- zdarzenie DstShift (12) jest zdefiniowane, ale nigdzie nie zapisywane;
- godzina zmiany czasu dla Kiszyniowa;
- brak `Net_ZoneCheck` przy starcie bez sieci;
- `tick()` nie stosuje offsetu bez NTP;
- próg pełnego naładowania w `ChargeTrend` bez histerezy;
- brak blokady na `ChargeTrend` między zadaniami.

## 13. Review follow-up (2026-12-16)

Fixes after the independent code review of PR #1, on the same branch; the current design is documented in English in
`architecture/power-management.md`.

- P1 light sleep: `esp_light_sleep_start()`, the timer and the GPIO wake-up setup are checked; refused or failed entries
  are paused and retried with a bound (`SleepEntryFailures`, `NightPolicy.h`), then the sleep gives up, restores the
  device through the common exit path and holds off for 15 min (`SleepBlock::SleepFailing`). New log event `SleepFailed`,
  wake cause `SleepError`.
- P1 time zone race: `Settings.cpp` publishes the zone through `core/ZoneMailbox.h` (generation counter, snapshot and
  generation taken together, acknowledged after applying). The HTTP-side `zone_dirty` write without the lock is gone too.
- P2 cut-off wait: bounded to 5 s (`LatchReleaseCheck`, `BatteryGuard.h`); PWR held past it leaves the latch open and the
  check runs on from the main loop; nothing closes the latch while it runs. New log event `CutOffHeld`.
- The `DstShift` event (12.5) is now written by `Net_ZoneCheck`.
- Host tests: `night_policy`, `battery_guard` extended, new `zone_mailbox` (incl. a two-thread run). Board validation of
  these fixes: pending, as everything in 12.5.
