#include "vehicle_physics.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <android/log.h>

#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>

#include <aml-psdk/game_sa/plugin.h>
#include <aml-psdk/game_sa/entity/Automobile.h>
#include <aml-psdk/game_sa/entity/PlayerPed.h>
#include <aml-psdk/game_sa/engine/Pad.h>
#include <aml-psdk/game_sa/base/Timer.h>
#include <aml-psdk/game_sa/other/HandlingData.h>

namespace
{
    bool g_enabled = true;

    // Body response is driven by measured vehicle acceleration, not by a
    // fixed angle tied directly to the accelerator/brake button states.
    float g_pitchSpring = 0.026f;
    float g_bodyDamping = 0.22f;
    float g_maxAngularStep = 0.010f;
    float g_pitchAccelerationGain = 12.0f;
    float g_rollAccelerationGain = 8.0f;
    float g_wheelieBoostDegrees = 11.0f;
    float g_burnoutSlipThreshold = 0.15f;

    using ProcessSuspensionFn = void(*)(CAutomobile*);
    ProcessSuspensionFn g_originalProcessSuspension = nullptr;

    constexpr float kRadiansPerDegree = 0.01745329251994329577f;
    constexpr float kMinimumTimeStep = 0.001f;

    struct VehicleDynamicsState
    {
        CAutomobile* vehicle = nullptr;
        bool hasPreviousVelocity = false;
        float previousLongitudinalSpeed = 0.0f;
        float previousLateralSpeed = 0.0f;
        float filteredLongitudinalAcceleration = 0.0f;
        float filteredLateralAcceleration = 0.0f;

        bool burnoutArmed = false;
        float burnoutTimer = 0.0f;
        float wheeliePulse = 0.0f;
    };

    VehicleDynamicsState g_state;

    bool g_loggedFirstHookCall = false;
    bool g_loggedPlayerVehicle = false;
    bool g_loggedBodyDynamics = false;
    bool g_loggedBurnoutProbe = false;
    bool g_loggedBurnoutArmed = false;
    bool g_loggedWheelieRelease = false;
    bool g_loggedWheelieApplied = false;

    void PhysicsLogInfo(const char* message)
    {
        __android_log_write(ANDROID_LOG_INFO, "Upgraded Vehicles", message);

        constexpr const char* paths[] = {
            "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/upgraded_vehicles_aml.log",
            "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/upgraded_vehicles_aml.log"
        };
        for (const char* path : paths)
        {
            if (FILE* file = std::fopen(path, "a"))
            {
                std::fprintf(file, "%s\n", message);
                std::fflush(file);
                std::fclose(file);
                break;
            }
        }

        if (logger)
            logger->Info("%s", message);
    }

    constexpr int kSettingsRevision = 2;
    constexpr uintptr_t kVtableHeaderEntries = 2;
    // Verified against the pinned aml-psdk Automobile.h:
    // CAutomobile::ProcessSuspension is virtual slot 71.
    constexpr uintptr_t kProcessSuspensionSlot = 71;
    constexpr const char* kAutomobileVtableSymbol = "_ZTV11CAutomobile";

    bool IsSupportedMuscleCar(const CAutomobile* car)
    {
        if (!car)
            return false;

        // Union of the 13-vehicle Muscle class list and the broader
        // GTA-series muscle-car category. This intentionally includes
        // muscle-style vehicles such as Buffalo, Hotknife, Hustler,
        // Picador, Uranus and Yosemite (19 supported IDs total).
        // IDs: Blade, Broadway, Buccaneer, Clover, Phoenix, Remington,
        // Sabre, Savanna, Stallion, Tahoma, Tampa, Tornado, Voodoo,
        // Buffalo, Hotknife, Hustler, Picador, Uranus and Yosemite.
        switch (car->m_nModelIndex)
        {
            case 402: case 412: case 434: case 439:
            case 475: case 518: case 534: case 536:
            case 542: case 545: case 549: case 554:
            case 558: case 566: case 567: case 575:
            case 576: case 600: case 603:
                return true;
            default:
                return false;
        }
    }

    void ResetVehicleState(CAutomobile* vehicle)
    {
        g_state = VehicleDynamicsState{};
        g_state.vehicle = vehicle;
    }

    void LoadConfiguration()
    {
        const int previousRevision =
            cfg->GetInt("SettingsRevision", 0, "Internal");

        if (previousRevision < kSettingsRevision)
        {
            ConfigEntry* revisionEntry =
                cfg->Bind("SettingsRevision", kSettingsRevision, "Internal");
            if (revisionEntry)
                revisionEntry->SetInt(kSettingsRevision);
            cfg->ClearLast();
            cfg->Save();

            if (logger)
                logger->Info(
                    "Configuration schema migrated to revision %d; existing Enabled setting preserved.",
                    kSettingsRevision);
        }

        g_enabled = cfg->GetBool("Enabled", true, "Physics");
        g_pitchSpring = std::clamp(
            cfg->GetFloat("PitchSpring", 0.026f, "Physics"),
            0.004f, 0.080f);
        g_bodyDamping = std::clamp(
            cfg->GetFloat("BodyDamping", 0.22f, "Physics"),
            0.03f, 0.90f);
        g_maxAngularStep = std::clamp(
            cfg->GetFloat("MaxAngularStep", 0.010f, "Physics"),
            0.001f, 0.035f);
        g_pitchAccelerationGain = std::clamp(
            cfg->GetFloat("PitchAccelerationGain", 12.0f, "Physics"),
            2.0f, 30.0f);
        g_rollAccelerationGain = std::clamp(
            cfg->GetFloat("RollAccelerationGain", 8.0f, "Physics"),
            1.0f, 24.0f);
        g_wheelieBoostDegrees = std::clamp(
            cfg->GetFloat("WheelieBoostDegrees", 11.0f, "Physics"),
            3.0f, 18.0f);
        g_burnoutSlipThreshold = std::clamp(
            cfg->GetFloat("BurnoutSlipThreshold", 0.15f, "Physics"),
            0.02f, 1.0f);

        if (logger)
        {
            logger->Info(
                "Configuration: Enabled=%s PitchSpring=%.3f BodyDamping=%.3f MaxAngularStep=%.3f PitchGain=%.1f RollGain=%.1f WheelieBoost=%.1f SlipThreshold=%.2f",
                g_enabled ? "true" : "false",
                g_pitchSpring,
                g_bodyDamping,
                g_maxAngularStep,
                g_pitchAccelerationGain,
                g_rollAccelerationGain,
                g_wheelieBoostDegrees,
                g_burnoutSlipThreshold);
        }
    }

    float SafeHandlingValue(float value, float fallback, float minimum, float maximum)
    {
        if (!std::isfinite(value))
            return fallback;
        return std::clamp(value, minimum, maximum);
    }

    void ApplyPitchResponse(
        CAutomobile* car,
        const CVector& forward,
        const CVector& up,
        const CVector& centreOfMassOffset,
        float pitch,
        float pitchRate,
        float targetPitch,
        float damping,
        float timeStep,
        float turnMass,
        float leverArm)
    {
        const float angularDelta = std::clamp(
            ((targetPitch - pitch) * g_pitchSpring -
                pitchRate * damping) * timeStep,
            -g_maxAngularStep * timeStep,
            g_maxAngularStep * timeStep);

        if (!std::isfinite(angularDelta) ||
            std::fabs(angularDelta) < 0.000001f)
            return;

        const float forceMagnitude = angularDelta * turnMass / leverArm;
        if (!std::isfinite(forceMagnitude))
            return;

        // A forward force below the centre of mass generates nose-up pitch.
        const CVector force = forward * forceMagnitude;
        const CVector point = centreOfMassOffset + up * -leverArm;
        car->ApplyTurnForce(force, point);
    }

    void ApplyRollResponse(
        CAutomobile* car,
        const CVector& right,
        const CVector& forward,
        const CVector& up,
        const CVector& centreOfMassOffset,
        float roll,
        float rollRate,
        float targetRoll,
        float damping,
        float timeStep,
        float turnMass,
        float leverArm)
    {
        const float angularDelta = std::clamp(
            ((targetRoll - roll) * (g_pitchSpring * 0.85f) -
                rollRate * (damping * 0.90f)) * timeStep,
            -g_maxAngularStep * timeStep,
            g_maxAngularStep * timeStep);

        if (!std::isfinite(angularDelta) ||
            std::fabs(angularDelta) < 0.000001f)
            return;

        // With the game's right/forward/up basis, an upward force at the
        // right side produces negative rotation around the forward axis.
        const float forceMagnitude = -angularDelta * turnMass / leverArm;
        if (!std::isfinite(forceMagnitude))
            return;

        const CVector force = up * forceMagnitude;
        const CVector point = centreOfMassOffset + right * leverArm;
        car->ApplyTurnForce(force, point);
    }

    void ProcessVehicleDynamics(CAutomobile* car)
    {
        CPad* pad = CPad::GetPad(0);
        CMatrix* matrix = car->GetMatrix();
        if (!pad || !matrix)
            return;

        const float timeStep = SafeHandlingValue(
            CTimer::ms_fTimeStep, 1.0f, 0.0f, 2.0f);
        if (timeStep <= kMinimumTimeStep)
            return;

        CVector forward = car->GetTopDirection();
        CVector up = car->GetAtDirection();
        CVector right = car->GetRightDirection();
        forward.Normalise();
        up.Normalise();
        right.Normalise();

        const float longitudinalSpeed = car->m_vecMoveSpeed.Dot(forward);
        const float lateralSpeed = car->m_vecMoveSpeed.Dot(right);

        if (!g_state.hasPreviousVelocity)
        {
            g_state.previousLongitudinalSpeed = longitudinalSpeed;
            g_state.previousLateralSpeed = lateralSpeed;
            g_state.hasPreviousVelocity = true;
            return;
        }

        const float rawLongitudinalAcceleration =
            (longitudinalSpeed - g_state.previousLongitudinalSpeed) / timeStep;
        const float rawLateralAcceleration =
            (lateralSpeed - g_state.previousLateralSpeed) / timeStep;

        g_state.previousLongitudinalSpeed = longitudinalSpeed;
        g_state.previousLateralSpeed = lateralSpeed;

        if (!std::isfinite(rawLongitudinalAcceleration) ||
            !std::isfinite(rawLateralAcceleration))
            return;

        // A short exponential filter prevents a one-frame speed fluctuation
        // from throwing the body. The time-step is in GTA's own frame units.
        const float filterAlpha = 1.0f - std::exp(-timeStep * 0.28f);
        g_state.filteredLongitudinalAcceleration +=
            (rawLongitudinalAcceleration -
                g_state.filteredLongitudinalAcceleration) * filterAlpha;
        g_state.filteredLateralAcceleration +=
            (rawLateralAcceleration -
                g_state.filteredLateralAcceleration) * filterAlpha;

        const float throttle = std::clamp(
            static_cast<float>(pad->GetAccelerate()) / 255.0f, 0.0f, 1.0f);
        const float brake = std::clamp(
            static_cast<float>(pad->GetBrake()) / 255.0f, 0.0f, 1.0f);

        tHandlingData* handling = car->m_pHandlingData;
        float suspensionForce = 1.0f;
        float suspensionDamping = 0.25f;
        float antiDive = 0.0f;
        float engineAcceleration = 5.0f;
        float centreOfMassHeight = std::fabs(car->m_vecCentreOfMass.z);

        if (handling)
        {
            suspensionForce = SafeHandlingValue(
                handling->m_fSuspensionForceLevel, 1.0f, 0.20f, 5.0f);
            suspensionDamping = SafeHandlingValue(
                handling->m_fSuspensionDampingLevel, 0.25f, 0.0f, 2.0f);
            antiDive = SafeHandlingValue(
                handling->m_fSuspensionAntiDiveMultiplier, 0.0f, 0.0f, 1.5f);
            engineAcceleration = SafeHandlingValue(
                handling->m_transmissionData.m_fEngineAcceleration,
                5.0f, 0.1f, 10.0f);
            centreOfMassHeight = std::fabs(
                SafeHandlingValue(handling->m_vecCentreOfMass.z,
                    car->m_vecCentreOfMass.z, -2.0f, 2.0f));
        }

        // Soft suspension allows more body movement. Stiffer handling gets a
        // smaller angle and a quicker return without editing global handling.
        const float suspensionSoftness = std::clamp(
            1.15f / suspensionForce, 0.65f, 1.55f);
        const float dampingScale = std::clamp(
            0.78f + suspensionDamping * 0.38f, 0.78f, 1.45f);
        const float antiDiveScale = std::clamp(
            1.0f - antiDive * 0.22f, 0.65f, 1.0f);
        const float enginePowerScale = std::clamp(
            engineAcceleration / 7.0f, 0.45f, 1.40f);

        // Burnout detection uses the two rear tyre slip values exposed by the
        // Android 2.00 PSDK. It does not fake wheelspin by altering handling.
        const float leftRearSlip = std::fabs(
            SafeHandlingValue(car->m_fWheelLongtitudeSlip[1], 0.0f, -10.0f, 10.0f));
        const float rightRearSlip = std::fabs(
            SafeHandlingValue(car->m_fWheelLongtitudeSlip[3], 0.0f, -10.0f, 10.0f));
        const float rearSlip = std::max(leftRearSlip, rightRearSlip);
        const float speedKmh = car->GetSpeedKmh();

        const bool burnoutInput =
            throttle >= 0.65f &&
            brake >= 0.45f &&
            speedKmh <= 28.0f;

        if (burnoutInput && !g_loggedBurnoutProbe)
        {
            g_loggedBurnoutProbe = true;
            char message[176];
            std::snprintf(message, sizeof(message),
                "BURNOUT_PROBE: throttle=%.2f brake=%.2f speed=%.1f km/h rear_slip=%.3f threshold=%.3f.",
                throttle, brake, speedKmh, rearSlip, g_burnoutSlipThreshold);
            PhysicsLogInfo(message);
        }

        if (burnoutInput && rearSlip >= g_burnoutSlipThreshold)
        {
            g_state.burnoutArmed = true;
            g_state.burnoutTimer = 42.0f;

            if (!g_loggedBurnoutArmed)
            {
                g_loggedBurnoutArmed = true;
                char message[144];
                std::snprintf(message, sizeof(message),
                    "BURNOUT_ARMED: model_id=%d rear_slip=%.3f speed=%.1f km/h.",
                    car->m_nModelIndex, rearSlip, speedKmh);
                PhysicsLogInfo(message);
            }
        }
        else if (g_state.burnoutArmed)
        {
            g_state.burnoutTimer -= timeStep;

            // Izzy-style launch: hold throttle and brake until the driven rear
            // tyres spin, then release the brake to convert stored launch
            // state into a short, damped nose-up response.
            if (brake <= 0.12f && throttle >= 0.55f &&
                g_state.burnoutTimer > 0.0f)
            {
                g_state.wheeliePulse = 1.0f;
                g_state.burnoutArmed = false;
                g_state.burnoutTimer = 0.0f;

                if (!g_loggedWheelieRelease)
                {
                    g_loggedWheelieRelease = true;
                    PhysicsLogInfo(
                        "WHEELIE_RELEASE: rear-wheel burnout detected; brake released under throttle.");
                }
            }
            else if (g_state.burnoutTimer <= 0.0f ||
                throttle < 0.20f)
            {
                g_state.burnoutArmed = false;
                g_state.burnoutTimer = 0.0f;
            }
        }

        // Decay the burnout impulse smoothly. It can only be initiated after
        // the rear-wheel slip condition above has been satisfied.
        g_state.wheeliePulse *= std::exp(-timeStep * 0.055f);
        if (g_state.wheeliePulse < 0.015f)
            g_state.wheeliePulse = 0.0f;

        const float pitch = std::asin(std::clamp(forward.z, -1.0f, 1.0f));
        const float roll = std::asin(std::clamp(right.z, -1.0f, 1.0f));
        const float pitchRate = car->m_vecTurnSpeed.Dot(right);
        const float rollRate = car->m_vecTurnSpeed.Dot(forward);

        float longitudinalPitch =
            g_state.filteredLongitudinalAcceleration *
            g_pitchAccelerationGain * suspensionSoftness;

        // Anti-dive reduces the nose-down response during hard braking.
        if (longitudinalPitch < 0.0f)
            longitudinalPitch *= antiDiveScale;

        const float normalPitchTarget = std::clamp(
            longitudinalPitch, -0.075f, 0.075f);

        const float wheelieBoost =
            g_state.wheeliePulse *
            g_wheelieBoostDegrees * kRadiansPerDegree *
            enginePowerScale;

        const float targetPitch = std::clamp(
            normalPitchTarget + wheelieBoost, -0.080f, 0.235f);

        const float targetRoll = std::clamp(
            -g_state.filteredLateralAcceleration *
                g_rollAccelerationGain * suspensionSoftness,
            -0.085f, 0.085f);

        const float leverArm = std::clamp(
            0.48f + centreOfMassHeight * 0.35f, 0.48f, 0.90f);
        const float turnMass = std::max(
            SafeHandlingValue(car->m_fTurnMass, 1000.0f, 100.0f, 100000.0f),
            100.0f);

        // The centre-of-mass vector is local to the vehicle. Transform only
        // its direction; ApplyTurnForce receives an offset, not a world point.
        const CVector centreOfMassOffset =
            matrix->TransformVector(car->m_vecCentreOfMass);

        const float bodyDamping = std::clamp(
            g_bodyDamping * dampingScale, 0.03f, 0.95f);

        ApplyPitchResponse(
            car, forward, up, centreOfMassOffset,
            pitch, pitchRate, targetPitch, bodyDamping,
            timeStep, turnMass, leverArm);

        ApplyRollResponse(
            car, right, forward, up, centreOfMassOffset,
            roll, rollRate, targetRoll, bodyDamping,
            timeStep, turnMass, leverArm);

        if (!g_loggedBodyDynamics)
        {
            g_loggedBodyDynamics = true;
            char message[208];
            std::snprintf(message, sizeof(message),
                "BODY_DYNAMICS: model_id=%d long_accel=%.5f lateral_accel=%.5f pitch_target=%.3f roll_target=%.3f suspension_softness=%.2f.",
                car->m_nModelIndex,
                g_state.filteredLongitudinalAcceleration,
                g_state.filteredLateralAcceleration,
                normalPitchTarget,
                targetRoll,
                suspensionSoftness);
            PhysicsLogInfo(message);
        }

        if (g_state.wheeliePulse > 0.15f && !g_loggedWheelieApplied)
        {
            g_loggedWheelieApplied = true;
            char message[192];
            std::snprintf(message, sizeof(message),
                "WHEELIE_APPLIED: model_id=%d target_pitch=%.3f rad pitch=%.3f rad rear_slip=%.3f speed=%.1f km/h.",
                car->m_nModelIndex, targetPitch, pitch, rearSlip, speedKmh);
            PhysicsLogInfo(message);
        }
    }

    void HookedProcessSuspension(CAutomobile* self)
    {
        if (!g_loggedFirstHookCall)
        {
            g_loggedFirstHookCall = true;
            char message[160];
            std::snprintf(message, sizeof(message),
                "HOOK_RUNTIME: ProcessSuspension entered; automobile=%p model_id=%d.",
                static_cast<void*>(self), self ? self->m_nModelIndex : -1);
            PhysicsLogInfo(message);
        }

        if (g_originalProcessSuspension)
            g_originalProcessSuspension(self);

        if (!g_enabled || !self)
            return;

        CVehicle* playerVehicle = FindPlayerVehicle(0, false);
        if (!playerVehicle || self != playerVehicle ||
            !IsSupportedMuscleCar(self))
        {
            if (!playerVehicle)
                ResetVehicleState(nullptr);
            return;
        }

        if (g_state.vehicle != self)
            ResetVehicleState(self);

        if (!g_loggedPlayerVehicle)
        {
            g_loggedPlayerVehicle = true;
            char message[128];
            std::snprintf(message, sizeof(message),
                "HOOK_RUNTIME: player is driving supported muscle car model_id=%d.",
                self->m_nModelIndex);
            PhysicsLogInfo(message);
        }

        ProcessVehicleDynamics(self);
    }
}

namespace UpgradedVehicles
{
    bool InstallPhysicsHooks()
    {
        if (!aml || !cfg)
        {
            if (logger)
                logger->Error("AML interface or configuration object is null; hook skipped.");
            return false;
        }

        LoadConfiguration();

        if (!g_enabled)
        {
            if (logger)
                logger->Info("Physics is disabled in the user's config; hook was not installed.");
            return false;
        }

        const uintptr_t gameBase = aml->GetLib("libGTASA.so");
        const uintptr_t gameLength = aml->GetLibLength("libGTASA.so");

        if (!gameBase || !gameLength)
        {
            if (logger)
                logger->Error(
                    "Cannot validate game library range (base=%p, size=%lu); hook skipped.",
                    reinterpret_cast<void*>(gameBase),
                    static_cast<unsigned long>(gameLength));
            return false;
        }

        void* gameHandle = aml->GetLibHandle("libGTASA.so");
        uintptr_t vtableAddress = gameHandle
            ? aml->GetSym(gameHandle, kAutomobileVtableSymbol)
            : 0;

        if (!vtableAddress)
            vtableAddress = aml->GetSym(gameBase, kAutomobileVtableSymbol);

        if (logger)
        {
            logger->Info(
                "Hook lookup: game=%p, size=%lu, handle=%p, CAutomobile vtable=%p",
                reinterpret_cast<void*>(gameBase),
                static_cast<unsigned long>(gameLength),
                gameHandle,
                reinterpret_cast<void*>(vtableAddress));
        }

        const uintptr_t requiredVtableBytes =
            (kVtableHeaderEntries + kProcessSuspensionSlot + 1) * sizeof(uintptr_t);

        if (!vtableAddress ||
            gameLength < requiredVtableBytes ||
            vtableAddress < gameBase ||
            (vtableAddress - gameBase) > (gameLength - requiredVtableBytes))
        {
            if (logger)
                logger->Error(
                    "CAutomobile vtable symbol is missing or outside libGTASA.so; hook skipped.");
            return false;
        }

        const auto* vtable = reinterpret_cast<const uintptr_t*>(vtableAddress);
        const uintptr_t target =
            vtable[kVtableHeaderEntries + kProcessSuspensionSlot];
        const uintptr_t normalizedTarget = target & ~static_cast<uintptr_t>(1);

        if (!target ||
            normalizedTarget < gameBase ||
            (normalizedTarget - gameBase) >= gameLength)
        {
            if (logger)
                logger->Error(
                    "CAutomobile::ProcessSuspension slot 71 points outside libGTASA.so; hook skipped.");
            return false;
        }

        if (logger)
            logger->Info(
                "ProcessSuspension slot 71 resolved to %p; attempting AML hook.",
                reinterpret_cast<void*>(target));

        const bool hookInstalled = aml->Hook(
            reinterpret_cast<void*>(target),
            reinterpret_cast<void*>(&HookedProcessSuspension),
            reinterpret_cast<void**>(&g_originalProcessSuspension));

        if (hookInstalled && g_originalProcessSuspension)
        {
            PhysicsLogInfo("HOOK_INSTALL: CAutomobile::ProcessSuspension installed successfully.");
            return true;
        }

        if (logger)
            logger->Error(
                "HOOK_INSTALL_FAILED: AML hook failed or did not return the original function; physics remains inactive.");
        __android_log_write(ANDROID_LOG_ERROR, "Upgraded Vehicles",
            "HOOK_INSTALL_FAILED: AML hook failed or did not return the original function; physics remains inactive.");
        return false;
    }
}
