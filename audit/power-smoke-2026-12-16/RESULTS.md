# PR #1 power management: smoke test on the board before the LVGL migration (2026-12-16)

Short smoke test of the merged power-management work (PR #1, `architecture/power-management.md`) on the board, taken
before any GUI refactor firmware was flashed. It is a continue-gate check, not the closure validation: everything in
`audit/power-2026-12-04/RAPORT.md` 12.5 that is not listed below stays **pending**.

## Conditions

- Board: Waveshare ESP32-S3-Touch-LCD-3.49, **V2** (`board_rev: "v2 te=18"`), USB Serial/JTAG MAC 28:84:85:92:C0:C4,
  powered from the host's USB (VBUS present, so USB-host rules apply), battery 4.10-4.12 V.
- Firmware: `v2.0.3-62-g234b71d` = `origin/main` after the merge of PR #1 (`234b71d`), built here with ESP-IDF v6.1
  (`./build.sh`, 0 compiler warnings) and flashed over USB with the asset pack. The board ran `v2.0.3-68-g8d9c393`
  (PR #1 branch before its last commits) before; its `/status`, `/power` and settings were saved first (`pre-flash/`).
- Exclusive use: the board's lock in the host's shared HIL lock directory (`/tmp/hw-locks`, Roundie's `hw_lock.py`
  protocol) was held for the whole session. The other ESP32 on this host (Roundie, MAC ...:87:98:7C) was not touched.
- No serial port was opened after the flash (opening it resets the board, RAPORT 12.4.6); everything below is HTTP.
- Evidence labels: **[HW] V2** observed through HTTP on the board.

## Results

| Check | Result | Evidence |
|---|---|---|
| Boot of the PR #1 firmware, power log `Boot` record | PASS [HW] V2: record 195, `reset: usb` (the flash) | `power-after-sleep.json` |
| `POST /cmd name=battsim` without `X-Phosphor` | PASS [HW] V2: `403` (11:51 and again 12:04) | `battsim-no-header.txt` |
| `battsim 3200` with the header, USB host connected | PASS [HW] V2: `{"battsim":3200}`, 30 s later no `BatteryLow`/`CutOff` record, board running (uptime continuous), `battsim 0` ends it | `battsim-usb-host.txt` |
| Night light sleep entry (temporary settings: custom window 11:40-12:03, `sleep=2` to bypass the USB-host block, `sleep_after=15`) | PASS [HW] V2: `NightStart` and `SleepEnter` at 11:54:35, board off the network from 11:54:41 | `night-sleep.txt`, records 196-197 |
| Timer steps and the wake-up at the end of the window (`WakeCause::Policy`) | PASS [HW] V2: `SleepExit` at 12:03:00, cause 4 (policy), block 2 (`not_night`), 504 s asleep, 17 timer steps, 0 stray wake-ups; `NightEnd` 12:03:00; answered again at 12:03:19; uptime continuous (no restart) | records 198-199, `night-sleep.txt` |
| Screen back after the wake-up | PASS [HW] V2 (by `/status`: `display:1`, `brightness:45`). Not looked at by a person | `display-off-on.txt` |
| `/display?on=0` then `on=1` | PASS [HW] V2: `display` 0 then 1, no restart; `/screen` while off returns the last frame (200, 220160 B) | `display-off-on.txt` |
| Settings restored after the test | PASS: read back byte-identical to the backup | `settings-restore-check.txt`, `settings-test.diff` (the full settings files hold the owner's location and stations and are kept out of the repository) |

Test-procedure note: `POST /api/settings` reads the raw body only with a non-form content type. The first attempt with
curl's default `application/x-www-form-urlencoded` answered `OK` and changed nothing; with `Content-Type: text/plain` it
applied. Existing behaviour (the handler reads `arg("plain")`), recorded here so later scripts send the right header.

## Not executed (needs a person at the board, a charger without host, a full night or a meter)

Touch, PWR and BOOT wake-ups on this firmware; the "BATTERY EMPTY" notice and the cut-off on battery; charger
detection; a full night; alarm inside the window; DST shift; forced light-sleep failures; current draw. These are the
items of RAPORT 12.5 and `power-management.md` 9 and remain **pending**.
