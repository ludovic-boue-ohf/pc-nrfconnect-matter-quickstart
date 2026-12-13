# Matter Thermostat with presets

This sample is the nRF Connect SDK **Matter Thermostat** sample
(`nrf/samples/matter/thermostat`, NCS v3.4.1) with the Matter Thermostat
cluster **Presets** feature enabled. For everything else (hardware, buttons,
LEDs, simulated temperature sensor, Thread and Wi-Fi configurations), see the
[documentation of the original sample](https://docs.nordicsemi.com/bundle/ncs-latest/page/nrf/samples/matter/thermostat/README.html).

## What changes compared to the original sample

- **Data model** (`src/default_zap/`): the Thermostat cluster on endpoint 1
  has `FeatureMap` `0x123` (Heating, Cooling, Auto and Presets) and adds:
  - attributes `PresetTypes`, `NumberOfPresets`, `ActivePresetHandle` and
    `Presets`;
  - commands `SetActivePresetRequest` and `AtomicRequest`/`AtomicResponse`
    (presets are edited with an atomic write).
- **Delegate** (`src/thermostat_delegate.*`): a Thermostat cluster delegate
  that provides the presets, adapted from
  `examples/thermostat/thermostat-common` in the Matter SDK. It supports one
  preset of each type (Occupied, Unoccupied, Sleep, Wake, Vacation,
  UserDefined) and has three built-in presets:

  | Preset     | Heating setpoint | Cooling setpoint |
  |------------|------------------|------------------|
  | Occupied   | 20.0 °C          | 26.0 °C          |
  | Unoccupied | 16.0 °C          | 30.0 °C          |
  | Sleep      | 18.0 °C          | 28.0 °C          |

  Unlike the Matter SDK example, activating a preset (or editing the active
  preset) applies its setpoints to `OccupiedHeatingSetpoint` and
  `OccupiedCoolingSetpoint`. When one of these setpoints is then changed
  directly (with a write or the `SetpointRaiseLower` command) to a value
  different from the active preset, the active preset is cleared
  (`ActivePresetHandle` becomes null).

Thermostat suggestions and schedules are not supported.

## Limitations

- Presets and the active preset are kept in RAM: after a reboot, the presets
  go back to the built-in ones and no preset is active.

## Building

From the root of this repository, with the nRF Connect SDK environment set
up:

```sh
west build -b nrf54lm20dk/nrf54lm20a/cpuapp --sysbuild samples/thermostat_presets
```

## Testing with chip-tool

The thermostat is on endpoint 1. For example, with node ID 1:

```sh
chip-tool thermostat read presets 1 1
chip-tool thermostat read active-preset-handle 1 1
# Activate the Unoccupied preset (the preset handle is the scenario value, 0x02)
chip-tool thermostat set-active-preset-request hex:02 1 1
chip-tool thermostat read occupied-heating-setpoint 1 1
# Change the heating setpoint directly: the active preset is cleared (null)
chip-tool thermostat write occupied-heating-setpoint 1700 1 1
chip-tool thermostat read active-preset-handle 1 1
```

## Regenerating the data model

The paths to the Matter SDK in `src/default_zap/thermostat.zap` are those of
the sample in the nRF Connect SDK. To regenerate the files in
`src/default_zap/` after editing the ZAP file, point these paths to the
`zcl.json` and `app-templates.json` files of your Matter SDK
(`modules/lib/matter/src/app/zap-templates/`), run
`west zap-generate -z src/default_zap/thermostat.zap`, then restore the paths.
