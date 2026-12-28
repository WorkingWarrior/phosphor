# Power management (Touch LCD 3.49)

Current implementation of screen power, night light sleep, the low-battery cut-off, charge inference, the power log and
the time-zone handling they depend on. Introduced by PR #1 (`fix/power-night-sleep`); the diagnosis and the board test
that led to it are in `audit/power-2026-12-04/RAPORT.md` (Polish). Evidence labels follow `README.md`.

Validation status: host tests **[HOST]** for every pure module below (run in CI, "Host tests" step). Physical
validation on the board **[HW]** of the review fixes (light-sleep failure path, bounded cut-off wait, zone hand-off) is
**pending**; see "Validation" at the end.

## 1. Modules and boundaries

| Module | Layer | Role | Hardware? | Host test |
|---|---|---|---|---|
| `app/power.h/.cpp` (`app::Power`) | application (power manager) | night light sleep, low-battery cut-off and battery latch, power log; reaches the screen, the pages and the input state through `app::PowerHost` | through `hal/` (`expander`, `buttons`, `sleep`, `usb`, `touch`) | none (orchestration) |
| `boards/touch349/Touch349Power.cpp` | board | screen off/on (transition, backlight PWM and supply), the `app::PowerHost` calls, the idle test that feeds `app::Power::tick` | yes | none |
| `hal/sleep.h/.cpp` | HAL | arms PWR, BOOT and the expander line as light-sleep wake-ups, one timer-bounded step, restores the edge interrupts | yes | none |
| `app/NightPolicy.h` | pure policy | may the bar sleep (`nightSleepBlock`), how long a step may last (`nightSecondsToEvent`), bounded retry of failed sleep entries (`SleepEntryFailures`) | no | `night_policy_host_test.cpp` |
| `app/BatteryGuard.h` | pure policy | low-battery cut-off decision (`BatteryGuard`), external power vs. held PWR after the latch release (`LatchReleaseCheck`) | no | `battery_guard_host_test.cpp` |
| `hal/charge_trend.h` (+ `hal/battery.cpp`) | pure filter | smoothed battery voltage and the inferred "charging" flag (no charge-status pin on this board) | no | `charge_trend_host_test.cpp` |
| `core/PowerLog.h/.cpp` | system service | persistent ring of power events in NVS, `GET /power` | NVS only | `power_log_host_test.cpp` (ring) |
| `core/TimeZone.h` | pure helpers | POSIX TZ with DST rules for known IANA zones (`tz_posixFor`), RTC shift on a DST change (`tz_rtcShift`) | no | `timezone_host_test.cpp` |
| `core/ZoneMailbox.h` | pure hand-off | zone report from the weather task / settings to the main loop, generation-counted | no | `zone_mailbox_host_test.cpp` |
| `gadget/Gadget.cpp` `Gadget_NightInputs` | application state | fills `NightInputs` from alarm, egg timer, radio, study, settings | no | through `NightPolicy` |
| `gadget/Radio.h` `Radio_Active` | application state | the speaker really plays or connects (as opposed to `Radio_On`, the user's intent) | no | none |

Rules kept by the implementation **[CODE]**:

- Decisions are pure functions of explicit inputs (`NightInputs`, readings with timestamps); the board code only gathers
  inputs and executes. This is the split the LVGL target architecture expects for `app/power`
  (`gui-lvgl/02-target-architecture.md` 3, `power.*`): the policy headers move unchanged, the orchestration moves out of
  `Touch349Board` in stage 4.
- Everything in this document runs on the main loop task (core 1), except the producers named in section 6. HTTP
  handlers do not touch this state: since GUI roadmap stage 4 they go through `DeviceApi`, whose calls run in the main
  loop (`firmware/main/device_api.cpp`). No `volatile` is used for synchronisation in the new code.
- Requested state is kept apart from actual state: `Radio_On` (intent) vs. `Radio_Active` (stream running or
  connecting); a radio whose stream failed for good keeps neither the board awake nor the alarm from restarting it.

## 2. Screen power (`setDisplayOn`, `backlightPower`)

Off: CRT collapse, backlight PWM faded to dark, then the AP3032 boost converter is switched off through BL_EN (TCA9554
EXIO1, V2 boards) and GPIO42 is left low. The AXS15231B panel itself is **not** put to sleep: on the board (audit T3,
2026-12-04) Sleep In and Display Off both stopped its touch interrupt, and a touch must wake the screen **[HW]**.
On: BL_EN first with the PWM dark, then the next render unfolds the page and fades the light up. Turning the screen on
also closes the battery latch (a PWR hold may have opened it) - except while a cut-off waits for PWR to come up
(section 4), when `setDisplayOn(true)` is refused.

## 3. Night light sleep

`sleepIfDue()` (main loop, once a second): logs night start/end and charge on/off transitions, then, after
`settings::sleepAfterS()` without input and with no touch or button down, asks `nightSleepBlock()`. Reasons that block
(stored in the log, append-only enum `SleepBlock`): `disabled`, `not_night`, `clock_invalid` (RTC year < 2024),
`alarm_near` (2 min lead), `ringing`, `timer`, `radio`, `study`, `usb_host` and `charging` (only with `sleep=1`), and
`sleep_failing` (a previous night sleep gave up, see below; holds for `NIGHT_SLEEP_HOLDOFF_S` = 15 min).

`nightSleep()`:

1. Screen off, IMU (`Motion_Sleep`) and Wi-Fi (`Net_Sleep`) off, `Adc_LoadStep()` so the cell's relaxation is not read as
   charging.
2. Wake sources: PWR (GPIO16) and BOOT (GPIO0) low level, mandatory. If either `gpio_wakeup_enable` or
   `esp_sleep_enable_gpio_wakeup` fails, the board does not sleep at all (nobody could wake it by hand) and logs
   `SleepFailed` stage 1.
3. Per step, with the expander mutex held from the INT clear until wake-up: the expander INT (GPIO8: touch, RTC, IMU) is
   a wake source only when its line is high after the clear (a stuck line would end every step at once); the timer is
   armed for `nightSecondsToEvent()` (at most 30 s, never past the end of the night window or the alarm lead). A step
   whose timer cannot be armed is not slept (stage 3): without it the policy would not be asked again before a hand.
4. `esp_light_sleep_start()` result **[CODE]**, ESP-IDF v6.1 `esp_sleep.h`:
   - `ESP_OK`: the run of failures ends; a GPIO wake is attributed to PWR, BOOT, a touch, or counted as a stray.
   - `ESP_ERR_SLEEP_REJECT` (a wake source was already active), `ESP_ERR_SLEEP_TOO_SHORT_SLEEP_DURATION`, others: the
     buttons and the touch are checked as after a wake-up (a hand refuses the entry), then the failure counts in
     `SleepEntryFailures`: an awake pause of 0.5, 1, 1.5, 2 s, and after 5 failures in a row the sleep ends with
     `WakeCause::SleepError`. Worst case 5 s of pauses, far below the 40 s task watchdog, never a busy loop.
   - `ESP_ERR_NOT_ALLOWED` (task stack not in internal RAM) cannot go away by itself: gives up at once.
   Every failure is logged (`SleepFailed`, stage 2 or 3, the `esp_err_t`, run and total); at most 5 records per night
   sleep, so no flash wear from a persistent fault.
5. After every wake-up, whatever caused it: `Net_ZoneCheck()` (DST shift of the RTC), battery reading at rest through
   the guard (section 4), fresh `NightInputs`; any block ends the sleep (`WakeCause::Policy`).
6. One restore path for every exit, failures included: wake sources disabled, GPIO interrupt types and enables restored
   (errors reported with `ESP_ERROR_CHECK_WITHOUT_ABORT`), Wi-Fi and IMU back on, `SleepExit` logged with cause, seconds,
   timer steps, strays and the ending block; a waking touch or press is swallowed; the screen comes back.

## 4. Low-battery cut-off

`BatteryGuard::feed()` gets every reading: the smoothed voltage while awake (`readSensors`, every 5 s) and a fresh
average at rest inside the night sleep. Thresholds: 3.40 V at rest, 3.30 V under load, 3.50 V re-arm after a cut-off
(NVS `rlcd/lowcut`); 3 readings under the threshold at least 4 s apart; readings outside 2.5-4.5 V are ignored; never
with a USB host or while charging is inferred. The rationale per threshold is in the header; none of it is measured on
this board's cell **[HYPOTHESIS]**.

`cutOff()`: log `CutOff`, store `lowcut=true`, show "BATTERY EMPTY" for 3 s if the screen was on, screen off, open the
latch (TCA9554 EXIO6 -> SYS_EN). On battery VSYS collapses within milliseconds. Still running means USB power or PWR held
(the PWR circuit feeds SYS_EN past the latch). `LatchReleaseCheck` decides:

- PWR up for 2 s in one go: external power. Latch closed again, `CutOffSkipped` (arg 1), `lowcut=false`, no new attempt
  for 30 min, screen back if it was on.
- The blocking wait ends after 5 s. If PWR is still down then (a stuck key, a hand on it) the latch **stays open**,
  `CutOffHeld` is logged and the check continues from the main loop (`pollLatchCheck`, every loop round, at most 50 ms
  apart). Meanwhile the screen stays dark (`setDisplayOn(true)` refused, so nothing closes the latch), the guard does not
  start a second cut-off, the night sleep does not start (inside one it ends with `WakeCause::Battery`), and the held
  press and its release are neither a tap nor a hold. On battery the board goes off the moment PWR comes up; on USB the
  check proves external power 2 s after the release and the board resumes. The hardware protection is never bypassed:
  no path closes the latch while the check is active.

Test hook: `POST /cmd name=battsim arg=<mV>` (3000-4500, 0 ends; 10 min) makes the guard see that voltage instead of the
ADC's. It can switch the board off, so it requires the `X-Phosphor` header (403 otherwise), like the settings API.

## 5. Charge inference (`ChargeTrend`)

No charge-status signal reaches the MCU. `ChargeTrend` (time-based, independent of the sample interval) smooths the
voltage (tau 50 s) and reads "charging" when the smoothed voltage is at or above 4.18 V, or has risen at least 15 mV over
a 10 min window (90 s debounce, at least 5 min of history). There is no latch, so a false positive drains out of the
window. `Adc_LoadStep()` (screen off, night sleep start) drops the history for 8 min so the relaxation rise of a
relieved cell is not read as a charger. All `Adc_*` calls run on the main loop (`/display` ->
`setDisplayOn` too: the HTTP task hands it over through `DeviceApi`), so `ChargeTrend` has a single writer and needs no
lock of its own. It is an inference with documented limits (header comment) **[HOST]** on
synthetic profiles, not measured on the board.

## 6. Time zone and RTC

The RTC holds local time. Sources of the zone, in priority order:

1. Settings `tz=` (settings file, POSIX TZ string, max 47 printable characters, must contain a digit: an IANA name would
   silently run as UTC because newlib here has no zone database). Applied by `settings::tick()` while set.
2. The weather service (Open-Meteo): IANA name and current UTC offset, posted by the weather task with
   `settings::setZone()`. `settings::tick()` turns it into a POSIX TZ with DST rules for the zones `TimeZone.h` knows
   (else a fixed offset), evaluated at the instant the offset was reported, not hours later.

`Net_SetTimezone()` stores the string (NVS `rlcd/tz`), sets `TZ` and asks the main loop to copy NTP time into the RTC
again. `syncTime()` records the UTC offset the RTC was written under (NVS `rlcd/rtc_off`). `Net_ZoneCheck()` (every
60 s in `Net_Loop`, after every night-sleep wake-up) moves the RTC when the DST offset changed while no NTP answer could
say so (Wi-Fi off all night) and logs `DstShift`. A build-time clock guess forgets the offset (`Net_ForgetRtcZone`).

**Concurrency [CODE].** The producers are the weather task (`setZone`) and `settings::apply` (asked by the HTTP task,
run in the main loop through `DeviceApi`, not serialised with the weather task). Both publish through
`ZoneMailbox` (`core/ZoneMailbox.h`): `publish()` / `invalidate()` bump a generation under a short portMUX critical section
(copy of at most 48 bytes); `tick()` takes the report and its generation in **one** critical section and acknowledges
that generation only after the TZ string is applied. A report published between take and acknowledge keeps a newer
generation and is applied on the next tick, nothing is applied twice. This replaces the former read-then-clear-flag
code, which lost an update published between its two critical sections and wrote `zone_dirty` from the HTTP task without
the lock. Everything downstream (`Net_SetTimezone`, `setenv`/`tzset`, `syncTime`, `rtc_off`, `Net_ZoneCheck`) runs on
the main loop only; the SNTP callback (lwIP task) only sets an atomic request bit. The rest of F-04 (the weather task
reading `lat`/`lon`/`fahrenheit` while `apply` rewrites them) is unchanged and stays in stage 2 of the GUI roadmap.

## 7. Power log (`PowerLog`)

40 records of 20 bytes in NVS namespace `plog`, one blob per slot (`r00`..`r39`), slot = sequence % 40; order from the
sequence number, no head pointer; one `nvs_set_blob` + commit per record, so a power cut loses at most the record being
written. Events and fields (append-only enums, stored values): `Boot`, `SleepEnter`, `SleepExit`, `Blocked`, `ChargeOn`,
`ChargeOff`, `NightStart`, `NightEnd`, `BatteryLow`, `CutOff`, `CutOffSkipped`, `DstShift`, `SleepFailed`, `CutOffHeld`;
`WakeCause`: none, touch, pwr, boot, policy, battery, sleep_error. Field meanings are documented next to each enum value
in `PowerLog.h`. Written only from the main loop; read by `GET /power` (HTTP task, beside the loop): `PowerLog`'s ring is guarded by its own mutex.

## 8. Public contracts added by PR #1

| Kind | Contract |
|---|---|
| HTTP | `GET /power`: JSON array, newest first, `[[seq, "YYYY-MM-DD hh:mm:ss", ev, arg, b, pct, mV, a, c, d], ...]`; `/status` unchanged |
| HTTP | `POST /cmd name=battsim arg=<mV>`: requires header `X-Phosphor` (403 without); reply `{"battsim":<mV>}` or `{"error":...}` |
| Settings file | `tz=` (POSIX TZ override, empty = automatic) |
| NVS `rlcd` | `lowcut` (bool, last run ended with a cut-off), `rtc_off` (int32, UTC offset in s the RTC was written under; absent = unknown), `tz` (string, key that existed before PR #1: the POSIX TZ applied last) |
| NVS `plog` | `r00`..`r39` (blob, `PowerRecord`, 20 bytes, packed; format frozen by `static_assert`) |
| Log enums | `SleepBlock`, `PowerEvent`, `WakeCause`: append-only |

## 9. Validation

| Item | Status |
|---|---|
| Policy, guard, latch check, charge trend, ring, TZ helpers, zone hand-off (incl. a two-thread stress run and the take/ack interleaving of the review) | **[HOST]** in CI |
| Firmware build, ESP-IDF v6.1, esp32s3 | CI "Build" step |
| Night sleep enter, touch/PWR/BOOT wake, re-sleep | **[HW]** board test F0 of 2026-12-04, but on firmware `9e612f6` (before PR #1's fixes, `audit/power-2026-12-04/f0/WYNIKI.md`); later board observations in `RAPORT.md` 12.4. PR #1 as a whole, review fixes included: **pending** (list in `RAPORT.md` 12.5) |
| Full night, DST shift of the RTC, alarm inside the night window, charger detection | **pending** |
| Light-sleep failure path (forced reject, stuck INT line), holdoff | **pending** (needs fault injection on the board) |
| Cut-off with PWR held past 5 s, on battery and on USB; `battsim` | **pending** |
| Current draw in night sleep, battery thresholds against the real cell | **pending** (needs a meter; no power claims before) |
