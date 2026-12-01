#pragma once

class CAutomobile;

namespace UpgradedVehicles
{
    // Returns true only when the AML hook is installed and the original
    // ProcessSuspension function pointer has been captured.
    bool InstallPhysicsHooks();
}
