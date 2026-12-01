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
    float g_strength = 0.00001f;
    float g_maxTorque = 0.12f;

    using ProcessSuspensionFn = void(*)(CAutomobile*);
    ProcessSuspensionFn g_originalProcessSuspension = nullptr;
    bool g_loggedFirstHookCall = false;
    bool g_loggedPlayerVehicle = false;
    bool g_loggedWheelieInput = false;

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
                std::fprintf(file, "%s\\n", message);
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

        // Model IDs: Buffalo, Voodoo, Hotknife, Stallion, Sabre,
        // Buccaneer, Remington, Blade, Clover, Hustler, Tampa,
        // Broadway, Tornado and Phoenix.
        switch (car->m_nModelIndex)
        {
            case 402: case 412: case 434: case 439: case 475:
            case 518: case 534: case 536: case 542: case 545:
            case 549: case 575: case 576: case 603:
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
        g_strength = std::clamp(
            cfg->GetFloat("FrontLiftStrength", 0.00001f, "Physics"),
            0.0f, 0.001f);
        g_maxTorque = std::clamp(
            cfg->GetFloat("MaxPitchTorquePerFrame", 0.12f, "Physics"),
            0.0f, 1.0f);

        if (logger)
        {
            logger->Info(
                "Configuration: Enabled=%s, FrontLiftStrength=%.8f, MaxPitchTorquePerFrame=%.4f",
                g_enabled ? "true" : "false",
                g_strength,
                g_maxTorque);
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

        if (!g_enabled || !self || !IsSupportedMuscleCar(self))
            return;

        CVehicle* playerVehicle = FindPlayerVehicle(0, false);
        if (!playerVehicle || self != playerVehicle)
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

        if (throttle < 0.05f || brake < 0.05f)
            return;

        if (!g_loggedWheelieInput)
        {
            g_loggedWheelieInput = true;
            char message[144];
            std::snprintf(message, sizeof(message),
                "HOOK_RUNTIME: simultaneous throttle/brake detected; throttle=%.2f brake=%.2f.",
                throttle, brake);
            PhysicsLogInfo(message);
        }

        const float dt = std::clamp(CTimer::ms_fTimeStep, 0.0f, 3.0f);
        const float turnMass = std::max(self->m_fTurnMass, 1.0f);
        const float impulse = std::clamp(
            turnMass * g_strength * throttle * brake * dt,
            0.0f,
            g_maxTorque);

        if (std::isfinite(impulse))
            self->m_vecTorque.x += impulse;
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
