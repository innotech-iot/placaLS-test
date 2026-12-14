# SCT013 current monitoring

Production firmware measures washing and dryer RMS current in milliamperes.
The driver uses calibrated `analogReadMilliVolts()` readings and removes the
DC bias by subtracting each measurement window's mean before calculating RMS.
It does not depend on EmonLib or estimate power/energy.

## Pin assignment

| Function | GPIO | Notes |
| --- | --- | --- |
| Washing current | 1 | Temporary ADC1 pin; originally GPIO4 |
| Dryer current | 7 | ADC1 |
| Network button | 4 | Preserved, including the 12-second portal event |

GPIO8/9 are already used by I2C. GPIO1 has no other assignment in this
repository. This is a firmware mapping only: the current board's sensor trace
does not move to GPIO1 automatically. Change `SCT013_WASHING_GPIO` in `sct013.h`
when the next board revision is available, resolving the button assignment first.

The ADC input must have an external DC bias near 1.65 V and suitable signal
conditioning/burden for the actual SCT013 model. Samples at/below 150 mV or
at/above 3100 mV, mean bias outside 1000–2300 mV, or insufficient samples
invalidate a window. These checks do not reliably detect an unplugged CT if
the bias circuit still produces a plausible voltage. Validate that case on
the actual board.

## State and timing

`sct013_start()` runs after factory settings are loaded and primes both
channels before saved machine history is checked. The background task measures
one channel at a time, each over 200 ms (10 cycles at 50 Hz, 12 at 60 Hz).
Samples have a minimum spacing of 200 us plus ADC conversion time. Each
channel normally updates about every 400 ms; actual timing depends on scheduling.
`sct013_get_state()` returns the current in mA, validity, active state and
measurement timestamp (milliseconds since boot).

Thresholds are copied from `factory_file.conf.machines.{washing,dryer}.current_conf`
at startup. Portal changes take effect after its normal save/restart flow.
Both configuration paths require unsigned integer mA values with
`operating > idle`.

- Current at/above `operating`: request occupied state.
- Current at/below `idle`: request free state.
- Between thresholds: keep the previous state and cancel a pending transition.
- A transition must persist across readings for at least 1000 ms.
- First valid reading classifies immediately; an initial dead band is occupied.
- Invalid settings/readings, an unavailable task, or readings older than 2000 ms
  are treated as occupied. Invalid readings cannot confirm machine startup.

The default machine mode now reads physical inputs. Explicit MQTT software mode
still reads `software_in`, including simulated current states. A physical busy
or invalid state rejects new actions with the existing result `-3`, even if the
saved history says free. The worker rechecks before issuing coin pulses.

## Calibration assessment

Current thresholds and sensor calibration are different quantities. The former
describe machine behavior in mA; the latter converts sensor voltage into current.
Automatic DC-bias removal is performed every window and requires no no-load
calibration command. `analogReadMilliVolts()` handles ADC voltage calibration;
it cannot determine the CT ratio, burden resistor or analog front-end gain.

Each channel has an independent build-time `SCT013_*_AMPS_PER_VOLT` constant.
The provisional value 21.05 comes from the supplied reference example and is
not a verified calibration for this board, CT model or this voltage-based
implementation. No fixed 100 mA noise cutoff is applied: that could erase real
standby current.

Before deploying current-based operation, validate both channels against a
reference current meter, with a stable known load and several current levels.
Adjust using `new_gain = old_gain * reference_ma / measured_ma`. Measure idle
noise and standby current separately, then choose thresholds with sufficient
margin and check short low-current intervals during a complete machine cycle.
Sensor ratio/burden and clipping must be checked before gain adjustment.

A factory calibration workflow is recommended if interchangeable sensors or
board variation require per-device accuracy near the thresholds. It should
accept a measured reference current for each channel, average stable readings,
reject invalid/clipped/near-zero signals, and persist independent gains for
production to load. Do not infer gain from `operating` or `idle` automatically.

This change intentionally does not add a factory calibration command or change
the binary `factory_file_t` layout: the sensor model/front end and the temporary
pin wiring still need bench validation. If per-device gain storage is added,
use a separately versioned calibration file or migrate the existing factory
format explicitly. The current loader reformats settings on a version/size
mismatch, so simply appending fields would risk losing Wi-Fi/broker settings.

## Verification

```sh
python3 test/sct013/run_host.py
python3 test/sct013/run_integration.py
python3 test/sct013/run_factory.py
```

Host tests cover RMS/DC removal, mA scaling, hysteresis/debounce, input routing,
software mode, invalid bias, stale readings and task creation failure. Hardware
accuracy, wiring, noise and complete wash/dryer cycles require bench testing.

References:

- [Espressif ADC API](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/adc.html)
- [ESP32-S3 GPIO/ADC mapping](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/gpio.html)
- Supplied example: `~/Downloads/laundryctrl (2)/laundryctrl/lib/sct013`.
