#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>
#include <aml-psdk/game_sa/plugin.h>
#include "vehicle_physics.h"

MYMODCFG(net.hesta.upgradedvehicles, Upgraded Vehicles, 0.1.0-alpha, hesta-lang)

ON_MOD_LOAD() {
    logger->SetTag("Upgraded Vehicles");
    if (!aml->GetLib("libGTASA.so")) {
        logger->Error("libGTASA.so was not found; initialization aborted.");
        return;
    }
    UpgradedVehicles::InstallPhysicsHooks();
    logger->Info("Upgraded Vehicles 0.1.0-alpha loaded for GTA SA Android.");
}
