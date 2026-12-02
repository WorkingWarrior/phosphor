# Baseline przed porządkami (2026-12-02)

Stan wyjściowy, z którym porównywane są zmiany z gałęzi `cleanup/post-idf-audit`.

## Kod i narzędzia

**Commit bazowy:** `bc66d3aaf26daa0e5f457bc6ef89fea73217b594` (`main`, równy `origin/main`).

**`git describe --tags`:** `v2.0.3-29-gbc66d3a` lokalnie. Fork na GitHubie nie ma tagów, więc CI liczy wersję `bc66d3a` (szczegóły niżej).

**ESP-IDF:**
- lokalnie `v6.1` z EIM, commit `fff9895c82d744c7237be8847347bdd1b07c6643`, czysty;
- w CI obraz Dockera `espressif/idf:v6.1` (`espressif/esp-idf-ci-action@v1`).

**Toolchain i narzędzia (lokalnie):**
- `xtensa-esp-elf-gcc` 15.2.0 (`esp-15.2.0_20251204`);
- CMake 4.5.1;
- Python 3.14.10.

**Target:** `esp32s3`. Konfiguracja: `firmware/sdkconfig.defaults`. Wygenerowany `sdkconfig` nie różni się od `firmware/sdkconfig`.

**Zależności zarządzane (`firmware/dependencies.lock`):**

| Komponent | Wersja |
|---|---|
| espressif/esp_audio_codec | 2.6.2 |
| espressif/mdns | 1.14.0 |
| espressif/qrcode | 0.1.0~2 |
| joltwallet/littlefs | 1.23.0 |
| idf | 6.1.0 |

**Lokalne komponenty:**
- `u8g2` 2.36.18: pobierany przy konfiguracji, SHA-256 `467236061a5f…564c`;
- `ricmoo_qrcode`: vendorowany.

## Build i testy

| Krok | Wynik |
|---|---|
| Czysty build lokalny (`idf.py build`, nowy katalog build i nowy sdkconfig) | OK |
| `python3 tools/test_check_i18n.py` | 31 testów, OK |
| `python3 tools/check_i18n.py` | 279 kluczy, PL 279, TR 279, 0 błędów, 11 ostrzeżeń |
| `lang_test` (g++ `-std=c++17 -Wall -Wextra -Wformat=2`) | all passed, 0 ostrzeżeń |
| `runner_fair_test` (g++ `-std=c++17 -Wall -Wextra`) | all passed (poza CI) |

## CI na forku

Run [46939414106](https://github.com/WorkingWarrior/phosphor/actions/runs/46939414106) (push `bc66d3a`), log w pliku `ci-build-job.log`.

**Job `build`: zaliczony** (4 min 18 s).
- Testy hosta: OK.
- Build w kontenerze: OK.
- Te same 40 ostrzeżeń co lokalnie.
- Artefakty i atestacja: OK.

**Job `pages`: porażka.**
- Przyczyna: `actions/configure-pages` zwraca `Get Pages site failed … Not Found`.
- Na forku GitHub Pages nie jest włączone. To ustawienie repozytorium, nie błąd kodu.

**Job `release`:** pominięty, bo to nie był tag.

**Wersja w CI:** `bc66d3a`, bo fork nie ma tagów (`git ls-remote --tags origin` zwraca 0).
- Build z takim numerem nie jest `x.y.z`.
- Mechanizm powiadomień o aktualizacjach (`UpdateCheck`) traktuje go jako nieznaną wersję.

**Ostrzeżenie z platformy:** akcje na Node.js 20 są przestarzałe (`checkout@v4`, `upload-artifact@v4`, `download-artifact@v4`, `configure-pages@v5`). Na razie GitHub wymusza dla nich Node 24.

## Rozmiary (`summary.txt`, `size.json2`, `size-components.*`)

| Region | Zajęte | Wielkość / wolne | Szczegóły |
|---|---|---|---|
| Obraz aplikacji | 1 780 517 B (`phosphor.bin` 1 780 640 B) | slot OTA 4 718 592 B (37,7%) | |
| Flash Code | 1 155 044 B | | `.text` |
| Flash Data | 499 824 B | | `.rodata` 499 552 B |
| DIRAM | 207 341 / 341 760 B | wolne 134 419 B | `.bss` 98 200, `.text` 83 395, `.data` 25 746 |
| IRAM | 16 384 / 16 384 B | **wolne 0 B** | `.text` 15 356, `.vectors` 1 028 |
| RTC FAST / SLOW | 112 / 36 B | | |

**`libmain.a`:**
- DIRAM 74 658 B (`.bss` 72 967 B);
- Flash Code 222 196 B;
- Flash Data 79 147 B.

Największe obiekty `.bss` są w `bss-top.txt`.

**IRAM jest zapełniony w 100%.** Każdy nowy `IRAM_ATTR` w kodzie projektu przesunie go poza limit albo wymusi zmianę konfiguracji.

## Ostrzeżenia kompilatora (`warnings.txt`)

Łącznie 40 wystąpień w 16 unikalnych miejscach. Wszystkie pochodzą z kodu projektu.

| Rodzaj | Wystąpienia | Miejsce |
|---|---|---|
| `-Wextra` (enum i nie-enum w wyrażeniu warunkowym) | 29 | 24 z `Px.h:43` |
| `-Wformat-truncation` | 10 | |
| `-Wunused-function` | 1 | `Wave.cpp:200` |
