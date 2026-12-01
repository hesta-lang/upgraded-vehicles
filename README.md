# Upgraded Vehicles

Experimental vehicle-physics plugin for GTA San Andreas Android 2.10 (ARM64), loaded through Android Mod Loader (AML).

## Current status

**0.1.0-alpha — experimental prototype**

The first prototype targets selected muscle cars. It adds a bounded pitch-torque impulse only when the player is driving one of those cars and holds the accelerator and service brake together.

The hook uses the actual `CAutomobile::ProcessSuspension` implementation from the PSDK vtable. The feature is **disabled by default** until its torque direction and intensity are validated in-game.

## Build

GitHub Actions builds the ARM64 shared library using:
- Android NDK r27c (`27.2.12479018`)
- AML 1.5 mod headers from `RusJJ/AndroidModLoader`
- GTA SA Plugin SDK from `AndroidModLoader/aml-psdk`

The artifact is `libUpgradedVehicles64.so`.

## Configuration

The mod uses AML's configuration system. Example initial values:

```ini
[Physics]
Enabled = false
FrontLiftStrength = 0.00001
MaxPitchTorquePerFrame = 0.12
```

## Limitations

- Android ARM64 / GTA SA 2.10 only.
- This alpha is not a full port of Izzy's Lively Vehicle Physics.
- The prototype does not edit global handling data.
- Torque tuning and the vehicle whitelist still require in-game testing.
