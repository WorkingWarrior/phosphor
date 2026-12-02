# Audyt techniczny i architektoniczny: Phosphor po migracji na ESP-IDF

**Stan repozytorium:** commit `bc66d3a` na `main`. Drzewo robocze czyste; audyt niczego w repozytorium nie zmienił. Wyjątek: test hosta `tools/test_check_i18n.py` zostawił nieśledzony katalog `tools/__pycache__/`.

**Środowisko:** ESP-IDF v6.1 z instalacji EIM (`idf.py --version` zwraca `ESP-IDF v6.1`), target `esp32s3`, GCC `esp-15.2.0`, domyślnie C23 i C++23.

**Metoda**
- Czysty build do katalogu tymczasowego, z osobnym `sdkconfig` poza repozytorium.
- Testy hosta, `idf.py size` i przegląd symboli przez `nm`.
- Graf include'ów zbudowany skryptem.
- Trzy niezależne przeglądy obszarów:
  - FreeRTOS i pamięć (Opus);
  - architektura (Sonnet);
  - jakość kodu i pozostałości po Arduino (Sonnet).
- Każde ustalenie P1/P2 zweryfikowałem osobiście w kodzie lub w źródłach IDF 6.1. Weryfikacja jest opisana przy każdym punkcie.

**Oznaczenia**
- **[ZWERYFIKOWANE]**: ścieżka wykonania prześledzona w kodzie lub w źródłach IDF.
- **[HIPOTEZA]**: mechanizm wiarygodny, ale nie odtworzony.
- Nic nie było testowane na płytce w ramach tego audytu.

Złożoność: S (do 1 h), M (kilka godzin), L (dzień lub więcej).

---

## 1. Wyniki builda i testów

| Pozycja | Wynik |
|---|---|
| Czysty build (`idf.py build`, sdkconfig wygenerowany od zera z `sdkconfig.defaults`) | **OK**, exit 0 |
| Rozmiar aplikacji | 1 780 517 B. Slot OTA ma 0x480000 (4,5 MB), zajętość 39% |
| DIRAM | 207 341 / 341 760 B (60,7%). `.bss` 98 KB, w tym `libmain` 73 KB. `.data` 25,7 KB |
| Flash: kod / rodata | ok. 1,25 MB / 500 KB. Fonty u8g2, `SETTINGS_PAGE` (26 KB) i grafika Fener są we flashu, nie w RAM |
| Klucze `sdkconfig.defaults` | Wszystkie 60 przyjęte. Brak nieznanych symboli; komunikaty `NOTE` w logu dotyczą Kconfigów samego IDF (nimble, fatfs) |
| Dryf `firmware/sdkconfig` względem świeżo wygenerowanego | Brak różnic |
| Ostrzeżenia kompilatora | **16 unikalnych miejsc** (40 wystąpień): 29× `-Wextra` „enumerated and non-enumerated type in conditional” (24 z nagłówka `Px.h:43`), 10× `-Wformat-truncation`, 1× `-Wunused-function` (`Wave.cpp:200 funnel`). Wszystkie przejrzane: obcięcia formatu są teoretyczne przy realnych zakresach wartości; żadne ostrzeżenie nie wskazuje na błąd |
| `python3 tools/test_check_i18n.py` | 31 testów, OK |
| `python3 tools/check_i18n.py` | 279 kluczy, PL 279, TR 279, 0 błędów, 11 ostrzeżeń |
| `lang_test` (jak w CI, `-Wall -Wextra -Wformat=2`) | all passed, bez ostrzeżeń |
| `runner_fair_test.cpp` | all passed. **CI go nie uruchamia** |
| CI (GitHub Actions) | **Nie uruchomiono.** Na forku Actions są wyłączone, więc nowy workflow nie przeszedł ani razu |

**Ograniczenia audytu**
- Brak testów na sprzęcie: dotyk, przyciski, sen, alarm i TLS przy niskim RAM nie były sprawdzane.
- Brak analizy statycznej narzędziami typu cppcheck lub clang-tidy (nie są zainstalowane). Zastępstwem był ręczny przegląd i grep.
- Kod vendorowany (`ExternLib`, `ricmoo_qrcode`) oceniony tylko pod kątem integracji.
- Nie sprawdziłem, czy obraz `espressif/idf:v6.1` używany przez `esp-idf-ci-action` istnieje.

---

## 2. Ustalenia

### P1: istotne ryzyko działania

#### R-01 · P1 · Pamięć/TLS · `firmware/src/core/UpdateCheck.cpp:80,91`
**Po pierwszym sprawdzeniu aktualizacji mbedTLS do końca pracy alokuje wyłącznie z wewnętrznego RAM.** [ZWERYFIKOWANE w źródłach IDF]

**Dowód**
- `sdkconfig.defaults:66` ustawia `CONFIG_MBEDTLS_DEFAULT_MEM_ALLOC=y`.
- W IDF 6.1 `esp_mbedtls_mem_calloc` przy tym ustawieniu woła zwykły `calloc` (`components/mbedtls/port/esp_mem.c:14`). Przy `SPIRAM_MALLOC_ALWAYSINTERNAL=4096` duże bufory TLS trafiają więc do PSRAM.
- `check()` najpierw ustawia `psramCalloc`, a potem „przywraca” `mbedtls_platform_set_calloc_free(internalCalloc, psramFree)`. To nie jest ustawienie domyślne, tylko jawne `MALLOC_CAP_INTERNAL`. Komentarz w linii 60 („precompiled mbedTLS allocates from internal RAM only”) to założenie z czasów rdzenia Arduino.
- Zadanie `update_check` startuje około 20 s po starcie.

**Skutki**
- Każda późniejsza sesja HTTPS (stacje radiowe `https://`, kolejne sprawdzenia aktualizacji) zabiera kilkadziesiąt KB z ok. 47 KB wolnego wewnętrznego RAM.
- Możliwe błędy handshake'u (`-1`/NO_MEM) i niedobory RAM dla Wi-Fi/lwIP w trakcie streamu.
- Konfiguracja wybrana właśnie dla „HTTPS radio obok reszty” jest po cichu unieważniana.

**Naprawa:** usunąć oba wywołania `mbedtls_platform_set_calloc_free` oraz funkcje `psramCalloc`, `internalCalloc` i `psramFree`. Domyślny alokator robi już to, co trzeba.

**Złożoność:** S. **Ryzyko regresji:** niskie.

**Weryfikacja:** logować `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)` przed i po połączeniu ze stacją HTTPS, raz przed pierwszym update-checkiem i raz po nim (można go wymusić przez `UPDATE_TEST_VERSION`). Po naprawie oba spadki powinny być małe i podobne.

---

### P2: błędy realne, ale o ograniczonym zasięgu lub wymagające warunków

#### R-02 · P2 (może być P1) · Współbieżność/boot · `gadget/Gadget.cpp:947-950`, `main/main.cpp:227` vs `:236`
**Wybór stacji przy starcie robi `Radio_Play(st); Radio_Stop();` zanim istnieje sieć.** [HIPOTEZA: wyścig niezreprodukowany; sekwencja wywołań ZWERYFIKOWANA]

**Dowód i ścieżka wykonania**
1. `board().begin()`, czyli `Gadget_Begin`, działa przed `Net_Begin()`, który inicjalizuje netif/lwIP.
2. `Radio_Play` (`Radio.cpp:679`) ustawia `want_on=true`, potem `cmd_pending=true` i budzi zadanie `radio` na CPU0.
3. Jeżeli to zadanie odczyta `want_on` przed `Radio_Stop()` z CPU1, zawoła `RadioStream_Open`. Wtedy `radio_net` (priorytet 4) robi `esp_http_client_open` bez zainicjalizowanego stosu TCP/IP.

**Skutek:** możliwa sporadyczna asercja lwIP (`Invalid mbox`) lub panic przy starcie. Okno jest bardzo krótkie, co tłumaczy, czemu nie było tego widać.

**Naprawa:** funkcja `Radio_Select(idx)`, która ustawia tylko `station` i `want_station`, bez `cmd_pending`.

**Złożoność:** S. **Ryzyko regresji:** niskie.

**Weryfikacja:**
- tymczasowo wstawić `vTaskDelay(5)` między Play a Stop: przed naprawą w logu powinien pojawić się błąd połączenia albo asercja;
- po naprawie log bootu nie powinien zawierać żadnej linii `radio_net`.

#### R-03 · P2 · Odporność/sieć · `core/Portal.cpp:157-161`, `:236`; `core/net.cpp:556`
**Portal konfiguracyjny może zawisnąć na zawsze na jednym kliencie.** [ZWERYFIKOWANE]

**Dowód:** pętla `httpd_req_recv` robi `if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;` bez limitu prób. `HttpServer.cpp` ma na to `RECV_TRIES=3`, ten kod nie.

**Ścieżka wykonania**
1. Telefon wysyła `/wifisave` z `Content-Length` i znika.
2. Jedyne zadanie serwera portalu kręci się w nieskończoność.
3. Jeśli Wi-Fi połączy się innym sposobem (Improv albo ponowna próba), `Portal_Stop()` → `httpd_stop()` czeka, aż zadanie się zatrzyma, czyli nigdy.
4. `setup()` nie wraca. TWDT jeszcze nie pilnuje głównego zadania, bo `Watchdog_Begin()` jest na końcu `setup()`.

**Skutek:** urządzenie zawieszone bez restartu.

**Naprawa:**
- limit prób, jak w `HttpServer.cpp`;
- przy okazji `body[384]` → `512` (najgorszy przypadek kodowania URL formularza to ok. 393 B);
- sprawdzanie wyniku `httpd_query_key_value`.

**Złożoność:** S. **Ryzyko regresji:** brak.

**Weryfikacja:** `nc 192.168.4.1 80`, wysłać nagłówki `POST /wifisave` z `Content-Length: 50` i bez ciała. Portal powinien obsługiwać inne żądania po ok. 15 s.

#### R-04 · P2 · Watchdog · `core/Watchdog.h:14-18`
**`Watchdog_Begin()` wyłącza nadzór zadania idle na CPU0.** [ZWERYFIKOWANE w `esp_system/task_wdt/task_wdt.c:580-591`]

**Dowód:** `esp_task_wdt_config_t cfg = {}`, więc `idle_core_mask = 0`. Przy zmianie maski `esp_task_wdt_reconfigure` wywołuje `unsubscribe_idle(old_mask)` i nie subskrybuje niczego nowego.

**Skutek**
- `CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0=y` i timeout 5 s z `sdkconfig.defaults` obowiązują tylko do końca `setup()`.
- Potem nic nie wykrywa zagłodzenia CPU0 przez zadania radio, `radio_net`, Motion czy Wi-Fi.
- Tak samo było w buildzie Arduino. To odziedziczona pułapka, nie skutek migracji.

**Naprawa:** `cfg.idle_core_mask = BIT(0);` (CPU0 pod nadzorem z timeoutem 40 s) albo komentarz, że wyłączenie jest celowe.

**Złożoność:** S. **Ryzyko regresji:** niskie; może ujawnić prawdziwy przestój CPU0, i o to właśnie chodzi.

**Weryfikacja:** pętla zajętości na CPU0 przez 45 s przy priorytecie 2 powinna wywołać TWDT.

#### Q-01 · P2 · Trwałość danych · `gadget/Settings.cpp:199-200`
**`save()` robi `::remove(PATH)` przed `::rename(TMP_PATH, PATH)`.** [ZWERYFIKOWANE]

**Dowód:** `lfs_rename` atomowo zastępuje istniejący plik (`littlefs/lfs.h:514-516`: „If the destination exists, it must match the source in type”). Wrapper `vfs_littlefs_rename` woła go bez dodatkowego `stat`.

**Skutek:** zanik zasilania między `remove` a `rename` kasuje plik ustawień (stacje, miasto, godziny nocne). Bez `remove` zapis byłby atomowy.

**Naprawa:** usunąć linię `::remove(PATH);`.

**Złożoność:** S. **Ryzyko regresji:** niskie.

**Weryfikacja:** dwukrotny zapis ustawień na urządzeniu, potem odczyt `/settings`.

#### Q-02 · P2 · Martwy kod z efektem ubocznym · `main/main.cpp:122-210`, `boards/touch349/Touch349Board.cpp:897-923`
**Cały mechanizm klawisza KEY w `main.cpp` jest martwy, ale `keyDown()` niesie odpytywanie dotyku i przycisków.** [ZWERYFIKOWANE]

**Dowód:** `Touch349Board::keyDown()` zawsze kończy się `return false;  // the gadget handles touches itself`, a wcześniej woła `checkButtons()` i `trackGesture()`.

**Martwy kod w konsekwencji**
- `handleKey`, `onShortPress`, `stepVolume`, `showBrief`, `applyTheme`, `toggleTheme`;
- `VOLUME_STEPS`, `LONG_PRESS_MS`, `VOLUME_HOLD_MS`, `DOUBLE_TAP_MS`;
- odczyt `rlcd/inverted`;
- `state.inverted` i pole `inverted` w `/status`;
- `Board::canInvert` i `setInverted`, których Touch349 nie nadpisuje.

**Skutek:** mylący kod w samym `main.cpp`. Pułapka: usunięcie `handleKey()` „bo martwe” wyłączy dotyk i przyciski. Komentarz `Board.h:75-76` („keyDown() stays false”) to maskuje.

**Naprawa:** przenieść odpytywanie z `keyDown()` do `tick()`, który pętla już woła, a potem usunąć łańcuch powyżej.

**Złożoność:** M. **Ryzyko regresji:** średnie, bo dotyczy jedynego wejścia.

**Weryfikacja:** na płytce sprawdzić dotyk, swipe, przyciski BOOT i PWR oraz wybudzanie ekranu.

#### Q-03 · P2 · Martwy kod / mylący log · `core/Audio.cpp:61`, `main/main.cpp:212-218,238`
**Rdzeniowy moduł Audio (I2S, ring buffer, `playbackTask`, generator sinusa) nie ma na tej płytce szans się uruchomić.** [ZWERYFIKOWANE]

**Dowód**
- `Audio_Begin` zwraca false, bo `!board().hasSpeaker()`.
- Touch349 kieruje głośność i beep do Radio (`ownSpeaker*`).
- `Audio_Play`, `Audio_StopPlayback`, `Audio_Playing` i `Audio_Level` nie mają wywołań spoza `Audio.cpp`.

**Skutki**
- Na każdym starcie log `W audio: unavailable`, choć dźwięk działa.
- Zbędne zadanie `audio_init` z 6 KB stosu.
- Dwa klucze „volume”: martwy `rlcd/volume` i prawdziwy `gadget/volume`.

**Naprawa:** zostawić `Audio_Volume`, `Audio_SetVolume` i `Audio_Beep` jako cienkie przejścia do Radio (lub wołać Radio wprost), resztę usunąć razem z `audioInitTask`.

**Złożoność:** M. **Ryzyko regresji:** nisko-średnie.

**Weryfikacja:** `/beep`, regulacja głośności, `/status` (`speaker`, `volume`), brak ostrzeżenia `audio` w logu.

#### A-01 · P2 · Spójność danych · `core/state.h:12`, `core/net.cpp:169-170,311`, `gadget/Gadget.cpp:57-71`
**Nazwy trybów są w dwóch identycznych tablicach indeksowanych enumem `Mode`, bez kontroli rozmiaru.** [ZWERYFIKOWANE; dziś 20 = 20, więc zgodne]

**Dowód:** `MODE_NAMES[(int)state.mode]` w `/status` (bez sprawdzenia zakresu) i `NAMES[]` z `state.mode = (Mode)i` w `/page`. Trzecia lista to `PAGES` w `Gadget.cpp`. `Mode::AquariumNight` nie ma żadnych użyć poza enumem i tymi tablicami.

**Skutek:** dodanie strony bez aktualizacji obu tablic daje odczyt poza tablicą w `/status`.

**Naprawa:**
- jedna tablica `constexpr const char *const MODE_NAMES[]` obok enuma;
- `static_assert(std::size(MODE_NAMES) == (size_t)Mode::App + 1)`;
- obie trasy w `net.cpp` korzystają z niej;
- opcjonalnie usunąć `AquariumNight`.

**Złożoność:** S. **Ryzyko regresji:** niskie.

**Weryfikacja:**
- build przechodzi;
- `curl /status` i `/page name=lava` działają jak wcześniej.

#### A-02 · P2 · Warstwy · `core/net.cpp:49-51,172-177`
**Jedyne naruszenie kierunku zależności: `core` dołącza `boards/touch349/gadget/Motion.h` dla diagnostyki w `/status`.** [ZWERYFIKOWANE grafem include'ów]

Poza tym nie ma żadnych cykli, a `hw/` jest czystym liściem.

**Skutek:** `core` nie da się oddzielić ani testować bez płytki. Pozostają `#ifdef BOARD_TOUCH349` w kodzie rdzenia.

**Naprawa:** `virtual std::string statusExtra()` w `Board` (domyślnie pusta), wypełniana przez Touch349.

**Złożoność:** S. **Ryzyko regresji:** niskie.

**Weryfikacja:**
- `diff` wyjścia `/status` przed i po zmianie;
- `grep -rn "boards/" firmware/src/core` zwraca pustkę.

#### B-01 · P2 · CI/CD · `.github/workflows/build.yml`
**Workflow po migracji nie został ani razu wykonany.** [ZWERYFIKOWANE: Actions na forku wyłączone, brak runów]

**Niesprawdzone elementy**
- `espressif/esp-idf-ci-action@v1` z `esp_idf_version: v6.1`, czyli czy obraz Dockera istnieje;
- uruchomienie `build.sh` w kontenerze, w tym `python3 tools/check_i18n.py`;
- pobranie u8g2 z GitHuba w trakcie konfiguracji;
- ścieżki artefaktów;
- deploy instalatora webowego z nowym bootloaderem v6.1.

**Skutek:** ścieżka wydania (release i Pages) jest niezweryfikowana. Pierwszy tag może dać zepsuty instalator.

**Naprawa:** włączyć Actions na forku i puścić `workflow_dispatch`, albo odpalić lokalnie obraz `espressif/idf:v6.1` z `./build.sh`.

**Złożoność:** S. **Ryzyko regresji:** brak.

**Weryfikacja:** zielony run i artefakt `firmware` z pięcioma plikami `.bin`.

---

### P3: drobne, ale warte zrobienia przy okazji

| ID | Kategoria | Miejsce | Opis i dowód | Naprawa | Zł. | Ryzyko | Weryfikacja |
|---|---|---|---|---|---|---|---|
| Q-04 | Błąd | `core/Improv.cpp:214` | `pass_len > 63` odrzuca 64-znakowy klucz hex PSK, który portal (`maxlength=64`) i `Wifi.cpp:74-76` (commit d9aa26f) obsługują. [ZWERYFIKOWANE] | `> 64` | S | brak | Improv z 64-znakowym kluczem |
| R-05 | Odporność | `hw/i2c_bsp.cpp:34-35` | `malloc(len+1)` przy każdym zapisie I2C, bez sprawdzenia NULL. Wywoływane z kilku zadań. [ZWERYFIKOWANE] | bufor na stosie z limitem długości | S | brak | amp on/off, Motion init dają ESP_OK |
| R-06 | Stos | `gadget/RadioStream.cpp:218` | `radio_net` robi handshake TLS na stosie 6 KB (UpdateCheck ma 10 KB, przykłady IDF 8 KB). [HIPOTEZA: brak pomiaru] | zmierzyć `uxTaskGetStackHighWaterMark` po połączeniu HTTPS; jeśli zostaje < 1 KB, dać 8192 | S | +2 KB RAM | log high-water mark |
| R-07 | Współbieżność | `core/HttpServer.cpp:34-38` | Mutex tworzony leniwie (`if (!mx) mx = xSemaphoreCreateMutex()`) z dwóch zadań. Okno wyścigu między `Net_Begin` a pierwszym `loop()`. [HIPOTEZA, okno mikrosekundowe] | tworzyć w `http::begin()` | S | brak | przegląd kodu |
| R-08 | RAM | `sdkconfig.defaults:35`, `core/UpdateCheck.cpp` | `ESP_TIMER_TASK_STACK_SIZE=8192`, a aplikacja nie tworzy callbacków `esp_timer` (grep). Zadanie `update_check` trzyma 10 KB wewnętrznego stosu na jedno żądanie dziennie. [ZWERYFIKOWANE] | wartość domyślna (3584); `update_check` tworzony na czas sprawdzenia lub stos w PSRAM (`xTaskCreatePinnedToCoreWithCaps`) | S | niskie | wolny RAM wewnętrzny w `/status` |
| R-09 | Odporność | `gadget/Snowglobe.cpp:107-109`, `gadget/Radio.cpp:670`, `gadget/RadioStream.cpp:216` | Alokacje PSRAM bez sprawdzenia NULL (`memset` lub `xStreamBufferCreateStatic` od razu). `Radio_Begin` ustawia `ready` mimo nieudanego `i2sBegin()`. [ZWERYFIKOWANE] | sprawdzenie i rezygnacja z funkcji | S | brak | przegląd kodu |
| Q-05 | Obsługa błędów | `core/Wifi.cpp:45-54,90,101,113`; `main/main.cpp:293`; `Touch349Board.cpp:334,347` | Ignorowane `esp_err_t` w łańcuchu `esp_netif_init`, `esp_wifi_init`, `set_mode`, `start`, `set_config` (w `Wifi.cpp` nie ma ani jednego logu). Ignorowany też wynik `esp_ota_mark_app_valid_cancel_rollback` (błąd oznacza cofnięcie aktualizacji przy następnym resecie). [ZWERYFIKOWANE] | `ESP_LOGE` przy błędzie, bez abortu | S | brak | build; log przy wymuszonym błędzie |
| Q-06 | Odporność | `core/net.cpp:133-134` | `ttl * 1000` na `uint32_t` przepełnia się dla `ttl > 4 294 967`; ujemne `atol` daje ogromną wartość. [ZWERYFIKOWANE] | ograniczyć do np. 86400 | S | brak | `/message?ttl=99999999` |
| Q-07 | Odporność | `gadget/RadioStream.cpp:41` | `atoi(Icy-metaint)` bez zakresu; ujemna wartość psuje parser strumienia. Bez naruszenia pamięci. [ZWERYFIKOWANE] | zakres 0..65535 | S | brak | przegląd kodu |
| Q-08 | Duplikacja | `core/Portal.cpp:91-106`, `core/HttpServer.cpp:63-79` | Dwa `urlDecode` | jeden w `Str.h` | S | niskie | zapis w portalu z `%`, `+`, UTF-8 |
| Q-09 | Duplikacja | `hw/i2c_equipment.cpp:185`, `Touch349Ui.cpp:33`, `gadget/Gadget.cpp:164` | Trzy kopie `weekday()` (Sakamoto). Pierwsza indeksuje `t[(m-1)%12]`, pozostałe `t[m-1]` | jedna funkcja | S | niskie | test hosta dla 12 miesięcy |
| Q-10 | Czytelność | 25 plików, ok. 190 miejsc | `(esp_timer_get_time() / 1000)` wklejone zamiast `millis()`, np. `net.cpp:185` ma `((esp_timer_get_time() / 1000) / 1000)` | `inline int64_t nowMs()` w małym nagłówku, potem sed | S (duży diff) | niskie | build bez zmian w `.bin` poza adresami |
| Q-11 | Martwy kod | `gadget/Wave.cpp:200` `funnel`; `gadget/ClockFaces.cpp:353` `MachineTimerDigits` (nie-static, bez deklaracji, 0 wywołań); `core/UpdateCheck.cpp:97-101` `UPDATE_TEST_VERSION` | [ZWERYFIKOWANE grepem] | usunąć pierwsze dwa; trzecie udokumentować | S | brak | build bez `-Wunused-function` |
| Q-12 | Zbędne kopie | `net.cpp:520,539,550,604`, `Improv.cpp:123,124,130,146,159`, `SettingsUi.cpp:500` | Ślady konwersji `String` → `std::string`: `.c_str()` przy przekazywaniu `std::string` (kopia; ucina na NUL) | usunąć `.c_str()` | S | brak | build |
| Q-13 | Komentarze | `main.cpp:43` („sketch”), `Board.h:75-76`, `Improv.cpp:119-120` (komentarz nad złą funkcją), `gadget/Gadget.h:3` (`design/retro`, nie istnieje; jest `design/retro-proto`), `build.yml:9` (`-R melihkoray/phosphor` w instrukcji weryfikacji atestacji forka) | Nieaktualne lub mylące | poprawić tekst | S | brak | — |
| B-02 | Build | `firmware/main/CMakeLists.txt:8` | Komponent `driver` w `PRIV_REQUIRES` jest zbędny: w v6.1 zawiera tylko legacy `i2c`, `touch_sensor` i `twai`, a kod nie dołącza żadnego z nich (mapa include'ów → komponenty). `spi_flash` i `vfs` też nie mają bezpośrednich include'ów; potrzebne tylko pośrednio. [ZWERYFIKOWANE] | usunąć `driver`; `spi_flash`/`vfs` sprawdzić buildem | S | niskie | czysty build |
| B-03 | Build | `firmware/main/CMakeLists.txt:2` | `file(GLOB_RECURSE ...)`: nowy plik `.cpp` nie trafi do builda bez rekonfiguracji. IDF w dokumentacji odradza glob z tego powodu | `CONFIGURE_DEPENDS` w `file(GLOB_RECURSE)` albo jawna lista | S | brak | dodać pusty `.cpp` i zbudować bez `reconfigure` |
| B-04 | Testy | `.github/workflows/build.yml:55-59` | `runner_fair_test.cpp` przechodzi lokalnie, ale żaden skrypt ani CI go nie uruchamia | dopisać dwie linie do kroku „Host tests” | S | brak | run CI |
| B-05 | Konfiguracja | `firmware/partitions.csv`, `build.sh:28`, `docs/manifest.json:9-13`, `core/Assets.cpp:34` | Offsety i podtyp partycji `assets` w czterech miejscach. Dziś zgodne (0x910000 = 9502720), nic tego nie pilnuje | `ASSETS_OFFSET` wyliczać z CSV w `build.sh` (`parttool.py` / `gen_esp32part.py`) albo 10-liniowy test w CI | S | brak | CI |
| B-06 | API | `boards/touch349/Touch349Ui.cpp:13,160` | `soc/rtc.h` / `rtc_clk_cpu_freq_get_config` tylko do wyświetlenia taktowania CPU: niskopoziomowe API, które bywa przenoszone między wersjami IDF | `esp_clk_cpu_freq()` z `esp_private/esp_clk.h` albo `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ` | S | brak | strona Info |
| B-07 | Ostrzeżenia | `gadget/Px.h:43` i 5 innych | `cond ? buf[y][x] : CLR` miesza enum i `uint8_t`; 29 z 40 ostrzeżeń | `(uint8_t)CLR` | S | brak | build z 0 × `-Wextra` |
| B-08 | Vendoring | `firmware/main/CMakeLists.txt:17-20` | Flaga `color_space=rgb_ele_order` dla `axs15231b`: decyzja odłożona do porządków | zmienić jedną linię w `esp_lcd_axs15231b.c:~83` (pole `rgb_ele_order` istnieje też w IDF 5.x) i usunąć flagę | S | niskie | ekran po flashu |

**Nie zgłaszam jako błędy**, bo sprawdziłem i są w porządku:
- ISR-y: `IRAM_ATTR`, wołają tylko funkcje bezpieczne w ISR, a serwis GPIO ISR działa bez flagi IRAM.
- Projekt `http::lock` / `unlock`: mutex z dziedziczeniem priorytetu, TWDT karmiony podczas OTA, brak cykli blokad.
- OTA: zapisy sekwencyjne, `esp_ota_abort` przy przerwaniu.
- Potok radia: StreamBuffer 1:1, timeouty I2S.
- Light sleep, czas `int64` (brak problemu przepełnienia jak przy `millis()`), bufory DMA w `MALLOC_CAP_DMA`, brak alokacji na ramkę.
- `#pragma once` wszędzie.
- Brak `printf` i brak sekretów w logach.

---

## 3. Ocena ogólna

Migracja jest **kompletna i czysta**.
- W źródłach nie ma żadnego API Arduino: millis, String, Serial, Wire, WiFi., HTTPClient, `delay()` ani makr `ARDUINO`.
- Build z ustawieniami `-Werror=all` daje 16 ostrzeżeń, z których żadne nie jest błędem.
- Konfiguracja jest powtarzalna: `dependencies.lock`, u8g2 z sumą SHA-256, wersja w `-DPHOSPHOR_VERSION`.
- Zgodność z urządzeniami w terenie (bootloader IDF 5.5 z rollbackiem, NVS, LittleFS) jest przemyślana i opisana.

Struktura modułów jest zdrowa:
- graf include'ów jest acykliczny, `hw/` to czysty liść;
- jest jedno naruszenie warstw (A-02);
- `main.cpp` jest krótki i czytelny.

Do poprawy są trzy obszary:
1. **Pamięć i TLS (R-01).** Jedyna poważna rzecz, odziedziczona z czasów Arduino, ale teraz działa na szkodę nowej konfiguracji.
2. **Odporność na rzadkie zdarzenia** (R-02, R-03, R-04, Q-01): zawieszenie portalu, wyścig przy starcie, wyłączony nadzór idle, nieatomowy zapis ustawień. Każde to kilka linii.
3. **Martwa elastyczność po erze wielu płytek** (Q-02, Q-03, część `Board`): mylący kod i jedna prawdziwa pułapka przy sprzątaniu (`keyDown`).

Nie ma potrzeby przebudowy architektury. Podział na komponenty IDF (`core`/`hw`/`board`) przy jednej płytce i ok. 27 tys. linii to nadinżynieria. Wymagałby przeniesienia definicji `board()`/`state`, przepisania wszystkich ścieżek include i nie skróciłby buildu.

---

## 4. Proponowana docelowa struktura repozytorium

Zmiany są minimalne. Większość drzewa zostaje.

```
firmware/
  CMakeLists.txt, sdkconfig.defaults, partitions.csv, dependencies.lock   (bez zmian)
  main/          main.cpp (bez martwej obsługi KEY), CMakeLists.txt (glob z CONFIGURE_DEPENDS, bez `driver`)
  components/
    u8g2/            (bez zmian: pobierany, SHA-256)
    ricmoo_qrcode/   (bez zmian)
    esp_lcd_axs15231b/  ← opcjonalnie: ExternLib/axs15231b + touch jako własny komponent, gdy flaga z B-08 zniknie
  src/
    core/        net.cpp bez include'ów płytki (Board::statusExtra), Audio.cpp zredukowany do przejść,
                 Portal.cpp z limitem prób; opcjonalnie Api.cpp wydzielony z net.cpp
    hw/          bez zmian (czysty liść)
    boards/touch349/
      Touch349Board.*  (odpytywanie dotyku w tick())
      gadget/
        Gadget.cpp       ← tylko pierścień stron, render, gesty
        WeatherFaces.cpp ← przejmuje drawSky/skyIcon/drawWeather (~330 linii z Gadget.cpp)
        TimerApp.cpp, GadgetCmd.cpp  (opcjonalnie)
  test/          + testy hosta dla urlDecode, Settings::parse, parseVersion, Improv framing
tools/, design/, assets/, docs/, media/   (bez zmian)
```

## 5. Do usunięcia, z uzasadnieniem

| Co | Dlaczego |
|---|---|
| `tools/__pycache__/` (nieśledzony) | artefakt testów z tego audytu; warto też dodać `__pycache__/` do `.gitignore` |
| `driver` w `PRIV_REQUIRES` | nieużywany komponent legacy (B-02) |
| `psramCalloc` / `internalCalloc` / `psramFree` i oba wywołania `mbedtls_platform_set_calloc_free` | R-01 |
| `handleKey` z helperami, `state.inverted`, `canInvert` / `setInverted` / `ownsPages` | martwe (Q-02), dopiero po przeniesieniu odpytywania do `tick()` |
| Ścieżka I2S/ring buffer/`playbackTask` w `Audio.cpp`, `audioInitTask`, klucz `rlcd/volume` | martwe na jedynej płytce (Q-03) |
| `funnel` (Wave.cpp), `MachineTimerDigits` (ClockFaces.cpp), `Mode::AquariumNight` | 0 użyć (Q-11, A-01) |
| `CONFIG_ESP_TIMER_TASK_STACK_SIZE=8192` | brak callbacków `esp_timer` (R-08) |

**Nie usuwać:**
- `design/` (33 MB, z czego `retro-proto` 32 MB): to źródła wygenerowanych assetów, do których odwołują się README i komentarze w kodzie;
- `tools/fener_lcd.py`: generator `GameFenerArt.*`.

## 6. Do zachowania bez zmian

- `core/Prefs`: cienki, poprawny wrapper NVS zgodny z formatem Preferences, potrzebny dla urządzeń aktualizowanych z Arduino.
- `core/Str.h`, przestrzeń nazw `http::` i wzorzec `lock`/`unlock`.
- Abstrakcja `Board`: przyciąć, nie usuwać. To granica rdzeń/sprzęt i przyszły punkt zaczepienia dla testów.
- `systemInit()` w `main.cpp` (dodać tylko log błędu `mark_app_valid`).
- Pobieranie u8g2 z kontrolą SHA-256, `dependencies.lock`, wersja przez `-DPHOSPHOR_VERSION`.
- Jeden komponent `main`.
- `sdkconfig.defaults`: geometria LittleFS, rollback, mbedTLS `DEFAULT_MEM_ALLOC` + `DYNAMIC_BUFFER` (poprawne, R-01 je tylko psuje).
- Tablica `App` w `Apps.h`: wzór na ewentualną tablicę stron ambient.
- `ExternLib` bez modyfikacji, poza ewentualną jedną linią z B-08.

## 7. Plan refaktoru (kolejność z zależnościami)

**Etap 0: zabezpieczenie**
1. **B-01:** uruchomić CI (workflow_dispatch). Wszystko dalej opiera się na zielonym buildzie w kontenerze.
2. **B-04:** dopisać `runner_fair_test` do CI.

**Etap 1: szybkie poprawki (S, każda osobnym commitem, niezależne)**

3. R-01 alokator mbedTLS.
4. Q-01 `remove` przed `rename`.
5. R-04 maska idle TWDT.
6. R-03 limit prób w portalu i `body[512]`.
7. Q-04 Improv 64.
8. R-02 `Radio_Select`.
9. R-07 mutex w `begin`.
10. R-05 bufor I2C na stosie.
11. Q-05 logi błędów Wi-Fi i OTA.
12. R-09 kontrole NULL.
13. Q-06 i Q-07 zakresy.
14. Porządki w buildzie:
    - B-02 `driver`;
    - B-03 `CONFIGURE_DEPENDS`;
    - B-07 rzutowanie w `Px.h`;
    - Q-11 martwe funkcje;
    - Q-13 komentarze;
    - R-08 stos `esp_timer`.

**Etap 2: właściwy refaktor (M)**

15. A-01 jedna tablica `MODE_NAMES` + `static_assert`.
16. A-02 `Board::statusExtra()`, a po nim usunięcie `#ifdef BOARD_TOUCH349` z rdzenia.
17. Q-08/Q-09 wspólne `urlDecode` i `weekday` (dopiero po kroku 18, żeby od razu mieć testy).
18. Testy hosta dla parserów (`urlDecode`, `Settings::parse`, `parseVersion`, ramki Improv).
19. Q-10 `nowMs()`: mechaniczny sed, osobny commit bez innych zmian.
20. Podział `Gadget.cpp`: najpierw pogoda do `WeatherFaces.cpp` (przeniesienie 1:1), potem opcjonalnie timer i komendy.
21. B-05 offsety partycji z jednego źródła.

**Etap 3: wymagające szczególnej ostrożności (testy na płytce)**

22. **Q-02:** przenieść odpytywanie dotyku do `tick()`, dopiero potem usunąć łańcuch KEY. Test: dotyk, swipe, BOOT, PWR, wybudzanie.
23. **Q-03:** zredukować `Audio.cpp`. Test: radio, głośność, `/beep`, alarm.
24. Przycięcie interfejsu `Board` (po krokach 22 i 23).
25. **R-06:** pomiar stosu `radio_net` na stacji HTTPS, ewentualnie 8 KB.
26. **B-08:** jedna linia w vendorowanym `axs15231b` i usunięcie flagi. Test: ekran po flashu.

**Podział**
- **Szybkie poprawki:** kroki 1–14.
- **Właściwy refaktor:** 15–21.
- **Ostrożnie:** 22–26 oraz R-02 (dotyka startu radia) i Q-01 (format zapisu, więc sprawdzić odczyt starego pliku).
