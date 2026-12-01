# Upgraded Vehicles

Experimental vehicle-physics plugin for GTA San Andreas Android 2.10 (ARM64), loaded through Android Mod Loader (AML).

## Current status

**0.1.0-alpha — experimental prototype**

The first implementation targets selected muscle cars and adds a bounded pitch-torque impulse while the player holds both accelerator and service brake. It hooks the PSDK virtual method `CAutomobile::ProcessSuspension` and uses PSDK vehicle-physics fields and controller input methods.

The feature is **disabled by default**. Enable it only for controlled testing; torque direction and strength still require in-game validation on the target GTA SA build.

## Build

GitHub Actions builds the ARM64 shared library using Android NDK r27d, AML headers from `RusJJ/AndroidModLoader`, and the GTA SA Plugin SDK from `AndroidModLoader/aml-psdk`.

The resulting artifact is `libUpgradedVehicles64.so`.

## Configuration

```ini
[Physics]
Enabled = false
FrontLiftStrength = 0.00001
MaxPitchTorquePerFrame = 0.12
```

## Limitations

- Android ARM64 / GTA SA 2.10 only.
- This alpha is not a full port of Izzy's Lively Vehicle Physics.
- No handling-file edits are made.
- The muscle-car whitelist and torque tuning require in-game validation.
