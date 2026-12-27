#include <clap/clap.h>

const void* CLAP_ABI probeFactory (const char* id);

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry {
    CLAP_VERSION,
    [] (const char*) { return true; },
    [] {},
    probeFactory
};
