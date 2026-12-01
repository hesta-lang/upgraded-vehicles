#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>

#include <android/log.h>
#include <cstdint>
#include <cstdio>

#include <aml-psdk/game_sa/plugin.h>
#include "vehicle_physics.h"

namespace
{
    constexpr const char* kLogTag = "Upgraded Vehicles";

    void LogInfo(const char* message)
    {
        __android_log_write(ANDROID_LOG_INFO, kLogTag, message);
        if (logger)
            logger->Info("%s", message);
    }

    void LogError(const char* message)
    {
        __android_log_write(ANDROID_LOG_ERROR, kLogTag, message);
        if (logger)
            logger->Error("%s", message);
    }
}

// This runs as soon as the dynamic linker maps the shared library.
// Do not use AML globals or logger here: their initialization may not have happened yet.
__attribute__((constructor))
static void UpgradedVehiclesOnLibraryMapped()
{
    __android_log_write(
        ANDROID_LOG_INFO,
        "Upgraded Vehicles",
        "ELF constructor reached: libUpgradedVehicles.so was mapped by the dynamic linker.");
}

MYMODCFG(net.hesta.upgradedvehicles, Upgraded Vehicles, 0.1.0-alpha, hesta-lang)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.3.0)
END_DEPLIST()

ON_MOD_PRELOAD()
{
    if (logger)
        logger->SetTag(kLogTag);

    LogInfo("AML called OnModPreLoad; plugin metadata was accepted.");
}

ON_MOD_LOAD()
{
    if (logger)
        logger->SetTag(kLogTag);

    LogInfo("AML called OnModLoad; beginning initialization.");

    if (!aml)
    {
        LogError("AML interface is null; initialization aborted.");
        return;
    }

    const uintptr_t gameBase = aml->GetLib("libGTASA.so");
    const uintptr_t gameLength = aml->GetLibLength("libGTASA.so");

    char message[192];
    std::snprintf(
        message,
        sizeof(message),
        "libGTASA.so: base=%p, mapped_size=%lu",
        reinterpret_cast<void*>(gameBase),
        static_cast<unsigned long>(gameLength));
    LogInfo(message);

    if (!gameBase)
    {
        LogError("AML did not find libGTASA.so; initialization aborted.");
        return;
    }

    UpgradedVehicles::InstallPhysicsHooks();
    LogInfo("Upgraded Vehicles initialization callback finished.");
}

ON_ALL_MODS_LOAD()
{
    LogInfo("AML called OnAllModsLoaded; plugin completed the AML load sequence.");
}
