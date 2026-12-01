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
    constexpr const char* kBootLogPaths[] = {
        "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/upgraded_vehicles_aml.log",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/upgraded_vehicles_aml.log"
    };

    void BootLog(const char* message)
    {
        for (const char* path : kBootLogPaths)
        {
            if (FILE* file = std::fopen(path, "a"))
            {
                std::fprintf(file, "%s\n", message);
                std::fflush(file);
                std::fclose(file);
                return;
            }
        }
    }

    void LogInfo(const char* message)
    {
        __android_log_write(ANDROID_LOG_INFO, kLogTag, message);
        BootLog(message);
        if (logger)
            logger->Info("%s", message);
    }

    void LogError(const char* message)
    {
        __android_log_write(ANDROID_LOG_ERROR, kLogTag, message);
        BootLog(message);
        if (logger)
            logger->Error("%s", message);
    }
}

__attribute__((constructor))
static void UpgradedVehiclesOnLibraryMapped()
{
    constexpr const char* message =
        "ELF_MAPPED: libUpgradedVehicles.so constructor reached.";
    __android_log_write(ANDROID_LOG_INFO, "Upgraded Vehicles", message);
    BootLog(message);
}

MYMODCFG(net.hesta.upgradedvehicles, Upgraded Vehicles, 0.2.0-alpha, hesta-lang)
NEEDGAME(com.rockstargames.gtasa)

// Keep the AML dependency-list export required by the repository's ABI validator,
// but leave it empty so no unverified minimum AML version is imposed.
BEGIN_DEPLIST()
END_DEPLIST()

ON_MOD_PRELOAD()
{
    if (logger)
        logger->SetTag(kLogTag);
    LogInfo("ON_MOD_PRELOAD: AML preload callback reached.");
}

ON_MOD_LOAD()
{
    if (logger)
        logger->SetTag(kLogTag);
    LogInfo("ON_MOD_LOAD: AML load callback reached.");

    if (!aml)
    {
        LogError("AML interface is null; initialization aborted.");
        return;
    }

    const uintptr_t gameBase = aml->GetLib("libGTASA.so");
    const uintptr_t gameLength = aml->GetLibLength("libGTASA.so");

    char message[192];
    std::snprintf(message, sizeof(message),
        "GAME_LIBRARY: libGTASA.so base=%p mapped_size=%lu",
        reinterpret_cast<void*>(gameBase),
        static_cast<unsigned long>(gameLength));
    LogInfo(message);

    if (!gameBase)
    {
        LogError("libGTASA.so was not found; physics hooks were not installed.");
        return;
    }

    const bool hooksInstalled = UpgradedVehicles::InstallPhysicsHooks();
    if (hooksInstalled)
        LogInfo("PHYSICS_INIT: hook installation succeeded; waiting for in-game callback diagnostics.");
    else
        LogError("PHYSICS_INIT_FAILED: plugin loaded, but vehicle physics hook was not installed.");
}

ON_ALL_MODS_LOAD()
{
    LogInfo("ON_ALL_MODS_LOAD: AML finished loading all mods.");
}
