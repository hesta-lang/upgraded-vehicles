#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>
#include <android/log.h>
#include <cstdio>

namespace
{
    constexpr const char* kTag = "AML Load Probe";
    constexpr const char* kLogPaths[] = {
        "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/aml_load_probe.log",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/aml_load_probe.log"
    };

    void Log(const char* message)
    {
        __android_log_write(ANDROID_LOG_INFO, kTag, message);
        if (logger)
            logger->Info("%s", message);

        for (const char* path : kLogPaths)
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
}

__attribute__((constructor))
static void AMLLoadProbeOnMapped()
{
    Log("PROBE_ELF_MAPPED: libAMLLoadProbe.so constructor reached.");
}

// Same metadata/callback pattern as the known-working Proper Shaders Mobile.
MYMODCFG(net.hesta.amlloadprobe, AML Load Probe, 0.1.0-alpha, hesta-lang)
NEEDGAME(com.rockstargames.gtasa)

ON_MOD_PRELOAD()
{
    if (logger)
        logger->SetTag("AML Load Probe");
    Log("PROBE_PRELOAD: AML called OnModPreLoad.");
}

ON_MOD_LOAD()
{
    Log("PROBE_LOAD: AML called OnModLoad.");
}

ON_ALL_MODS_LOAD()
{
    Log("PROBE_ALL_LOADED: AML called OnAllModsLoaded.");
}
