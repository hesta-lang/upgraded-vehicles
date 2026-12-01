#include "vehicle_physics.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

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
    bool g_enabled = false;
    float g_strength = 0.00001f;
    float g_maxTorque = 0.12f;

    using ProcessSuspensionFn = void(*)(CAutomobile*);
    ProcessSuspensionFn g_originalProcessSuspension = nullptr;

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

    void HookedProcessSuspension(CAutomobile* self)
    {
        if (g_originalProcessSuspension)
            g_originalProcessSuspension(self);

        if (!g_enabled || !self || !IsSupportedMuscleCar(self))
            return;

        // Never add player input to traffic/NPC vehicles.
        CVehicle* playerVehicle = FindPlayerVehicle(0, false);
        if (!playerVehicle || self != playerVehicle)
            return;

        CPad* pad = CPad::GetPad(0);
        if (!pad)
            return;

        const float throttle = std::clamp(
            static_cast<float>(pad->GetAccelerate()) / 255.0f, 0.0f, 1.0f);
        const float brake = std::clamp(
            static_cast<float>(pad->GetBrake()) / 255.0f, 0.0f, 1.0f);

        if (throttle < 0.05f || brake < 0.05f)
            return;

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
    void InstallPhysicsHooks()
    {
        g_enabled = cfg->GetBool("Enabled", false, "Physics");
        g_strength = std::clamp(
            cfg->GetFloat("FrontLiftStrength", 0.00001f, "Physics"),
            0.0f, 0.001f);
        g_maxTorque = std::clamp(
            cfg->GetFloat("MaxPitchTorquePerFrame", 0.12f, "Physics"),
            0.0f, 1.0f);

        // PSDK declares ProcessSuspension at CAutomobile vtable slot 71.
        // Resolve the game's implementation rather than hooking the PSDK wrapper.
        void* gameHandle = aml->GetLibHandle("libGTASA.so");
        const uintptr_t vtableAddress = gameHandle
            ? aml->GetSym(gameHandle, "_ZTV11CAutomobile")
            : 0;

        if (!vtableAddress)
        {
            logger->Error("CAutomobile vtable symbol was not found; physics hook skipped.");
            return;
        }

        const auto* vtable = reinterpret_cast<const uintptr_t*>(vtableAddress);
        constexpr unsigned kItaniumVtableHeaderEntries = 2;
        constexpr unsigned kProcessSuspensionSlot = 71;
        const uintptr_t target =
            vtable[kItaniumVtableHeaderEntries + kProcessSuspensionSlot];

        if (!target)
        {
            logger->Error("CAutomobile::ProcessSuspension target is null; hook skipped.");
            return;
        }

        if (aml->Hook(
                reinterpret_cast<void*>(target),
                reinterpret_cast<void*>(&HookedProcessSuspension),
                reinterpret_cast<void**>(&g_originalProcessSuspension)))
        {
            logger->Info(
                "CAutomobile::ProcessSuspension hook installed (physics enabled=%s)",
                g_enabled ? "true" : "false");
        }
        else
        {
            logger->Error("Failed to hook CAutomobile::ProcessSuspension.");
        }
    }
}
