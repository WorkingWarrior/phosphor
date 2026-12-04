# F0: test snu na płytce (2026-12-04, 09:48–10:04)

## Warunki

- Firmware: `v2.0.3-58-g9e612f6`, czyli obraz z flasha identyczny z `build/phosphor.bin`.
- Płytka zasilana z USB podłączonego do hosta, bateria w trakcie ładowania (3,86 V).
- Ustawienia tymczasowe: `night=4`, okno 09:40–11:00, `sleep=2`. Wartość `sleep=2` jest potrzebna, bo przy `sleep=1` host USB blokuje sen.
- Kopia ustawień: `settings-backup.txt`. Konfiguracja przywrócona o 10:04:30, odczyt identyczny bajt w bajt (`settings-after-restore.txt`).
- Port szeregowy nie był otwierany w trakcie testu.
- Wpływ USB:
  - VSYS zasila VBUS przez D1, a nie bateria.
  - Izolacja GPIO42 i stan BL_EN nie zależą od źródła zasilania, więc wynik dla podświetlenia dotyczy też pracy na baterii.
  - Wartość `sleep=2` omija jedynie warunek „host USB / ładowanie”.

## Wyniki

Obserwacje użytkownika: [O]. Pomiary przez HTTP i log kernela hosta: [U].

| Test | Wynik |
|---|---|
| Wejście w sen | ✓ Płytka zniknęła z sieci o 09:48:57 [U] |
| Podświetlenie w czasie snu | ✗ **Świeci stale, widoczny ostatni obraz** [O]. **B1 potwierdzone.** Panel nie jest uśpiony (B2) |
| Wybudzenie dotykiem | ✓ Jedno dotknięcie wystarczyło [O]. Uptime ciągły (2343 s), brak restartu, `brightness=45`, `dim=45` [U]. Przebiegu jasności przy wybudzeniu nie zaobserwowano |
| Ponowny sen | ✓ ~60 s po wybudzeniu (09:51:25, 09:56, 10:00:58) [U] |
| Podświetlenie w kolejnym śnie | ✗ Znowu świeci [O] |
| Wybudzenie PWR (krótko) | ✓ [O]. Uptime ciągły (2602 s) [U] |
| Wybudzenie BOOT | ✓ [O], przy drugiej próbie. Uptime ciągły (335 s), brak zdarzeń USB [U] |
| Wybudzenie timerem | Nie testowane dziś; ✓ test 3.12 |

## Incydent 09:58:49

- Restart od zera: `reset: power`, USB odłączone i ponownie wyliczone w logu kernela.
- Użytkownik prawdopodobnie nacisnął RESET zamiast BOOT. Na ESP32-S3 reset pinem EN raportuje POWERON.
- Druga, jednoznaczna próba BOOT wybudziła płytkę bez restartu. Nie uznaję tego za błąd firmware'u.

## Wnioski

- Wszystkie trzy wejścia ręczne budzą płytkę bez restartu.
- Podświetlenie i panel pozostają aktywne podczas light sleep, zgodnie z B1 i B2.
