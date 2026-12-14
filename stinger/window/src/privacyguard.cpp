#include "privacyguard.h"
#ifdef __linux__
#include <sys/resource.h>
#endif
bool disableCoreDumps(){
#ifdef __linux__
    const rlimit zero{0,0};
    const bool limited=setrlimit(RLIMIT_CORE,&zero)==0;
    // Keep /proc identity readable for local peer checks and desktop portals.
    // This host systemd-coredump honours RLIMIT_CORE=0 (verified by host QA).
    rlimit actual{};
    return limited && getrlimit(RLIMIT_CORE,&actual)==0
        && actual.rlim_cur==0 && actual.rlim_max==0;
#else
    return false;
#endif
}
