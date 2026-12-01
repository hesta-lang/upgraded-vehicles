#include <mod/amlmod.h>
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

// Checkpoint 1: dynamic linker mapped this ELF, before AML callbacks.
__attribute__((constructor))
static void AMLLoadProbeOnMapped()
{
    Log("PROBE_ELF_MAPPED: libAMLLoadProbe.so constructor reached.");
}

MYMOD(net.hesta.amlloadprobe, AML Load Probe, 0.1.0-alpha, hesta-lang)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.3.0)
END_DEPLIST()

// Checkpoint 2: AML accepted the mod metadata.
ON_MOD_PRELOAD()
{
    Log("PROBE_PRELOAD: AML called OnModPreLoad.");
}

// Checkpoint 3: AML invoked the plugin load callback.
ON_MOD_LOAD()
{
    Log("PROBE_LOAD: AML called OnModLoad.");
}

// Checkpoint 4: AML completed the complete mod loading sequence.
ON_ALL_MODS_LOAD()
{
    Log("PROBE_ALL_LOADED: AML called OnAllModsLoaded.");
}
