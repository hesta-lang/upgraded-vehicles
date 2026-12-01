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

    // Deliberately independent of AML's logger: the ELF constructor runs before AML globals exist.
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

// Same early-load checkpoint used by the working 32-bit SA Companion AML plugin.
// Do not access AML globals or logger before AML has initialized them.
__attribute__((constructor))
static void UpgradedVehiclesOnLibraryMapped()
{
    constexpr const char* message =
        "ELF_MAPPED: libUpgradedVehicles.so constructor reached.";
    __android_log_write(ANDROID_LOG_INFO, "Upgraded Vehicles", message);
    BootLog(message);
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

    LogInfo("ON_MOD_PRELOAD: AML accepted the plugin metadata.");
}

ON_MOD_LOAD()
{
    if (logger)
        logger->SetTag(kLogTag);

    LogInfo("ON_MOD_LOAD: AML invoked the plugin entry point.");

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
        "GAME_LIBRARY: libGTASA.so base=%p mapped_size=%lu",
        reinterpret_cast<void*>(gameBase),
        static_cast<unsigned long>(gameLength));
    LogInfo(message);

    if (!gameBase)
    {
        LogError("libGTASA.so was not found; physics hooks were not installed.");
        return;
    }

    UpgradedVehicles::InstallPhysicsHooks();
    LogInfo("PHYSICS_INIT: initialization callback finished.");
}

ON_ALL_MODS_LOAD()
{
    LogInfo("ON_ALL_MODS_LOAD: AML finished loading all mods.");
}
