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

namespace
{
    bool g_enabled = true;

    // The controller asks the chassis for a small, bounded nose-up angle.
    // ApplyTurnForce converts the rear-ground force into angular velocity
    // using the game's own turn-mass calculation.
    float g_targetPitchDegrees = 8.0f;
    float g_pitchCorrection = 0.020f;
    float g_pitchDamping = 0.25f;
    float g_maxAngularStep = 0.012f;
    float g_pitchLeverArm = 0.45f;

    using ProcessSuspensionFn = void(*)(CAutomobile*);
    ProcessSuspensionFn g_originalProcessSuspension = nullptr;

    CAutomobile* g_controlledVehicle = nullptr;
    bool g_loggedFirstHookCall = false;
    bool g_loggedPlayerVehicle = false;
    bool g_loggedWheelieInput = false;
    bool g_loggedWheelieApplied = false;

    constexpr float kRadiansPerDegree = 0.01745329251994329577f;

    void PhysicsLogInfo(const char* message)
    {
        __android_log_write(ANDROID_LOG_INFO, "Upgraded Vehicles", message);

        // Keep runtime diagnostics in the same file as the AML boot trace.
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

    constexpr int kSettingsRevision = 1;
    constexpr uintptr_t kVtableHeaderEntries = 2;
    // Verified against aml-psdk/game_sa/entity/Automobile.h:
    // CAutomobile::ProcessSuspension is virtual slot 71.
    constexpr uintptr_t kProcessSuspensionSlot = 71;
    constexpr const char* kAutomobileVtableSymbol = "_ZTV11CAutomobile";

    bool IsSupportedMuscleCar(const CAutomobile* car)
    {
        if (!car)
            return false;

        // All 13 vehicles in the broad GTA SA Muscle class, plus the three
        // muscle-style models already supported by the original prototype.
        // Model IDs: Blade, Broadway, Buccaneer, Clover, Phoenix, Remington,
        // Sabre, Savanna, Stallion, Tahoma, Tampa, Tornado, Voodoo,
        // Buffalo, Hotknife and Hustler.
        switch (car->m_nModelIndex)
        {
            case 402: case 412: case 434: case 439:
            case 475: case 518: case 534: case 536:
            case 542: case 545: case 549: case 566:
            case 567: case 575: case 576: case 603:
                return true;
            default:
                return false;
        }
    }

    void LoadConfiguration()
    {
        // Earlier alpha builds created Enabled=0 because the feature defaulted
        // to false. Migrate that one-time default so existing installs also
        // start enabled. Later user changes to Enabled are preserved.
        const int settingsRevision =
            cfg->GetInt("SettingsRevision", 0, "Internal");

        if (settingsRevision < kSettingsRevision)
        {
            ConfigEntry* enabledEntry =
                cfg->Bind("Enabled", true, "Physics");
            if (enabledEntry)
                enabledEntry->SetBool(true);
            cfg->ClearLast();

            ConfigEntry* revisionEntry =
                cfg->Bind("SettingsRevision", kSettingsRevision, "Internal");
            if (revisionEntry)
                revisionEntry->SetInt(kSettingsRevision);
            cfg->ClearLast();

            cfg->Save();

            if (logger)
                logger->Info(
                    "Configuration migrated: Enabled=1 by default (revision %d).",
                    kSettingsRevision);
        }

        g_enabled = cfg->GetBool("Enabled", true, "Physics");
        g_targetPitchDegrees = std::clamp(
            cfg->GetFloat("TargetPitchDegrees", 8.0f, "Physics"),
            1.0f, 12.0f);
        g_pitchCorrection = std::clamp(
            cfg->GetFloat("PitchCorrection", 0.020f, "Physics"),
            0.001f, 0.08f);
        g_pitchDamping = std::clamp(
            cfg->GetFloat("PitchDamping", 0.25f, "Physics"),
            0.01f, 0.90f);
        g_maxAngularStep = std::clamp(
            cfg->GetFloat("MaxAngularStep", 0.012f, "Physics"),
            0.001f, 0.04f);
        g_pitchLeverArm = std::clamp(
            cfg->GetFloat("PitchLeverArm", 0.45f, "Physics"),
            0.20f, 0.90f);

        if (logger)
        {
            logger->Info(
                "Configuration: Enabled=%s, TargetPitch=%.2f deg, Kp=%.4f, Kd=%.3f, MaxAngularStep=%.4f, LeverArm=%.2f",
                g_enabled ? "true" : "false",
                g_targetPitchDegrees,
                g_pitchCorrection,
                g_pitchDamping,
                g_maxAngularStep,
                g_pitchLeverArm);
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
        if (g_controlledVehicle && g_controlledVehicle != playerVehicle)
            g_controlledVehicle = nullptr;

        if (!playerVehicle || self != playerVehicle ||
            !IsSupportedMuscleCar(self))
            return;

        if (!g_loggedPlayerVehicle)
        {
            g_loggedPlayerVehicle = true;
            char message[128];
            std::snprintf(message, sizeof(message),
                "HOOK_RUNTIME: player is driving supported muscle car model_id=%d.",
                self->m_nModelIndex);
            PhysicsLogInfo(message);
        }

        CPad* pad = CPad::GetPad(0);
        if (!pad)
            return;

        const float throttle = std::clamp(
            static_cast<float>(pad->GetAccelerate()) / 255.0f, 0.0f, 1.0f);
        const float brake = std::clamp(
            static_cast<float>(pad->GetBrake()) / 255.0f, 0.0f, 1.0f);
        const float speedKmh = self->GetSpeedKmh();

        // Do not lift a stationary car. The requested angle ramps in with
        // road speed and with both pedals, avoiding a binary force spike.
        const float speedFactor = std::clamp(speedKmh / 25.0f, 0.0f, 1.0f);
        const float inputLevel = throttle * brake * speedFactor;
        const bool wheelieRequested =
            throttle >= 0.05f && brake >= 0.05f && inputLevel >= 0.05f;

        if (wheelieRequested)
        {
            g_controlledVehicle = self;

            if (!g_loggedWheelieInput)
            {
                g_loggedWheelieInput = true;
                char message[160];
                std::snprintf(message, sizeof(message),
                    "WHEELIE_INPUT: throttle=%.2f brake=%.2f speed=%.1f km/h input=%.2f.",
                    throttle, brake, speedKmh, inputLevel);
                PhysicsLogInfo(message);
            }
        }
        else if (g_controlledVehicle != self)
        {
            return;
        }

        CMatrix* matrix = self->GetMatrix();
        if (!matrix)
        {
            g_controlledVehicle = nullptr;
            return;
        }

        CVector forward = self->GetTopDirection();
        CVector up = self->GetAtDirection();
        CVector right = self->GetRightDirection();
        forward.Normalise();
        up.Normalise();
        right.Normalise();

        // Positive pitch is nose-up. Project the car's angular velocity onto
        // its local right axis so the effect still works at any heading.
        const float pitch = std::asin(std::clamp(forward.z, -1.0f, 1.0f));
        const float pitchRate = self->m_vecTurnSpeed.Dot(right);

        const float targetPitch = wheelieRequested
            ? g_targetPitchDegrees * kRadiansPerDegree * inputLevel
            : 0.0f;

        // Stop managing the vehicle once the added motion has naturally
        // settled. This avoids changing normal pitch behavior indefinitely.
        if (!wheelieRequested &&
            std::fabs(pitch) < 0.012f &&
            std::fabs(pitchRate) < 0.003f)
        {
            g_controlledVehicle = nullptr;
            return;
        }

        const float timeStep = std::clamp(CTimer::ms_fTimeStep, 0.0f, 2.0f);
        if (timeStep <= 0.0f)
            return;

        const float angularDelta = std::clamp(
            ((targetPitch - pitch) * g_pitchCorrection -
                pitchRate * g_pitchDamping) * timeStep,
            -g_maxAngularStep * timeStep,
            g_maxAngularStep * timeStep);

        if (!std::isfinite(angularDelta) || std::fabs(angularDelta) < 0.000001f)
            return;

        const float turnMass = std::max(self->m_fTurnMass, 1.0f);
        const float forceMagnitude =
            angularDelta * turnMass / g_pitchLeverArm;

        // ApplyTurnForce expects a world-space force and a point relative to
        // the vehicle origin. Offset it below the current centre of mass:
        // a forward force at the rear-ground level creates nose-up rotation.
        CVector centreOfMassOffset =
            matrix->TransformVector(self->m_vecCentreOfMass);
        CVector force = forward * forceMagnitude;
        CVector point = centreOfMassOffset - up * g_pitchLeverArm;

        if (std::isfinite(forceMagnitude))
            self->ApplyTurnForce(force, point);

        if (wheelieRequested && !g_loggedWheelieApplied)
        {
            g_loggedWheelieApplied = true;
            char message[192];
            std::snprintf(message, sizeof(message),
                "WHEELIE_APPLIED: model_id=%d target=%.3f rad pitch=%.3f rad speed=%.1f km/h delta_omega=%.5f.",
                self->m_nModelIndex, targetPitch, pitch, speedKmh, angularDelta);
            PhysicsLogInfo(message);
        }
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

        // AML also exposes symbol lookup by mapped library base address.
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
