// The check PORTING.md asks of the header: HostService.h compiles in a file of its own, with every
// type it names that is not yet ported only declared (HostForward.h). And once each, that the small
// helpers added for the port do what they say.
#include "HostService.h"
#include "HostServiceInternal.h"

#include <cstdio>

using namespace conspire::host;

int main()
{
    int failures = 0;
    const auto check = [&] (bool ok, const char* what) { if (! ok) { std::printf ("FAILED: %s\n", what); ++failures; } };

    check (sizeof (InstrumentHostService) > 0, "the service is a complete type");

    bool ran = false;
    check (withHardwareClaimLock (fs::temp_directory_path() / "hostage-header-test.json", [&] { ran = true; }) && ran,
           "the machine-wide lock is taken and the work runs");

    const auto on = cm::MidiMessage::noteOn (2, 60, (std::uint8_t) 100);
    check (on.isNoteOn() && on.getChannel() == 2 && on.getNoteNumber() == 60 && on.getVelocity() == 100, "a note-on reads back");
    check (cm::MidiMessage::noteOn (1, 60, (std::uint8_t) 0).isNoteOff(), "velocity 0 is a note-off");

    const auto id = cb::uuid();
    check (id.size() == 36 && id[14] == '4' && id != cb::uuid(), "a uuid is dashed, version 4 and new each time");

    check (cb::iso8601 (0) == "1970-01-01T00:00:00.000Z", "the epoch in ISO 8601");

    std::printf (failures == 0 ? "HoSTage header: all passed\n" : "HoSTage header: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
