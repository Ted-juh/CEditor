// Program.h — which program the shared code is running in (Modus Operandi plan, step 9).
//
// INFOrmant and Interrogator share the code in CE/shell: the window and its web view, the MIDI
// ports, the settings. What differs is the name, which the person reads in messages and the MIDI
// system shows other programs; the prefix of the environment variables that override a folder
// (INFORMANT_DATA_DIR); and the function on the page that receives MIDI. Each program defines
// program() once, beside its main(), and so does each test program.

#pragma once

#include <string>

namespace moshell
{

struct Program
{
    std::string name;            // "INFOrmant": in messages, the window, the MIDI client name
    std::string environment;     // "INFORMANT": INFORMANT_DATA_DIR, INFORMANT_LOG, ...
    std::string receiver;        // "informantReceive": window.<receiver>(batch) on the page
};

const Program& program();

} // namespace moshell
