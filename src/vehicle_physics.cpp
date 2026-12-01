#include "vehicle_physics.h"
#include <algorithm>
#include <cmath>
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>
#include <aml-psdk/game_sa/plugin.h>
#include <aml-psdk/game_sa/entity/Automobile.h>
#include <aml-psdk/game_sa/engine/Pad.h>
#include <aml-psdk/game_sa/base/Timer.h>

namespace {
bool g_enabled = false;
float g_strength = 0.00001f;
float g_maxTorque = 0.12f;

bool IsSupportedMuscleCar(const CAutomobile* car) {
    if (!car) return false;
    switch (car->m_nModelIndex) {
        case 402: case 412: case 434: case 439: case 475:
        case 518: case 534: case 536: case 542: case 545:
        case 549: case 575: case 576: case 603:
            return true;
        default: return false;
    }
}

DECL_HOOK(void, AutomobileProcessSuspension, CAutomobile* self) {
    AutomobileProcessSuspension(self);
    if (!g_enabled || !IsSupportedMuscleCar(self)) return;

    CPad* pad = CPad::GetPad(0);
    if (!pad) return;

    const float throttle = std::clamp(static_cast<float>(pad->GetAccelerate()) / 255.0f, 0.0f, 1.0f);
    const float brake = std::clamp(static_cast<float>(pad->GetBrake()) / 255.0f, 0.0f, 1.0f);
    if (throttle < 0.05f || brake < 0.05f) return;

    const float dt = std::clamp(CTimer::ms_fTimeStep, 0.0f, 3.0f);
    const float turnMass = std::max(self->m_fTurnMass, 1.0f);
    const float impulse = std::clamp(turnMass * g_strength * throttle * brake * dt, 0.0f, g_maxTorque);
    if (std::isfinite(impulse)) self->m_vecTorque.x += impulse;
}
}

namespace UpgradedVehicles {
void InstallPhysicsHooks() {
    g_enabled = cfg->GetBool("Enabled", false, "Physics");
    g_strength = std::clamp(cfg->GetFloat("FrontLiftStrength", 0.00001f, "Physics"), 0.0f, 0.001f);
    g_maxTorque = std::clamp(cfg->GetFloat("MaxPitchTorquePerFrame", 0.12f, "Physics"), 0.0f, 1.0f);
    HOOK(AutomobileProcessSuspension, CAutomobile::ProcessSuspension);
    logger->Info("Vehicle physics hook installed (enabled=%s)", g_enabled ? "true" : "false");
}
}
