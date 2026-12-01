# Upgraded Vehicles

Experimental vehicle-physics plugin for **GTA San Andreas Android 2.00 (32-bit / ARMv7)**, loaded through Android Mod Loader (AML).

## Current status

**0.1.0-alpha — experimental prototype**

The first prototype targets selected muscle cars. It adds a bounded pitch-torque impulse only when the player is driving one of those cars and holds the accelerator and service brake together.

The hook uses the game's `CAutomobile::ProcessSuspension` implementation through the PSDK. The feature is **disabled by default** until its torque direction and intensity are validated in-game.

## Build target

- GTA San Andreas Android 2.00, 32-bit
- ABI: `armeabi-v7a` (ARMv7)
- Android platform target: API 21
- Android NDK r27c (`27.2.12479018`)
- AML mod headers from `RusJJ/AndroidModLoader`
- GTA SA Plugin SDK from `AndroidModLoader/aml-psdk`

The GitHub Actions artifact is `libUpgradedVehicles.so` under `libs/armeabi-v7a/`.

## Configuration

The mod uses AML's configuration system. Example initial values:

```ini
[Physics]
Enabled = false
FrontLiftStrength = 0.00001
MaxPitchTorquePerFrame = 0.12
```

## Limitations

- Android ARMv7 / GTA SA 2.00 only.
- This alpha is not a full port of Izzy's Lively Vehicle Physics.
- The prototype does not edit global handling data.
- Torque tuning, vtable compatibility and the vehicle whitelist still require in-game testing.
