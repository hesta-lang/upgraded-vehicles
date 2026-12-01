#include <mod/amlmod.h>
#include <android/log.h>

namespace
{
    constexpr const char* kTag = "AML Load Probe";

    void Log(const char* message)
    {
        __android_log_write(ANDROID_LOG_INFO, kTag, message);
    }
}

// Confirms that Android's dynamic linker mapped this ELF before AML callbacks.
__attribute__((constructor))
static void AMLLoadProbeOnMapped()
{
    Log("PROBE_ELF_MAPPED: libAMLLoadProbe.so reached its ELF constructor.");
}

MYMOD(net.hesta.amlloadprobe, AML Load Probe, 0.1.0-alpha, hesta-lang)
NEEDGAME(com.rockstargames.gtasa)

// Keep the same mandatory AML dependency-list export as the main plugin.
BEGIN_DEPLIST()
END_DEPLIST()

ON_MOD_PRELOAD()
{
    Log("PROBE_PRELOAD: AML accepted the plugin metadata.");
}

ON_MOD_LOAD()
{
    Log("PROBE_LOAD: AML invoked OnModLoad.");
}

ON_ALL_MODS_LOAD()
{
    Log("PROBE_ALL_LOADED: AML completed its mod loading sequence.");
}
