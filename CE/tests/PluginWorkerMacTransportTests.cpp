#include "InstrumentHost/PluginWorkerSharedMemory.h"
#include <iostream>

using namespace conspire::host::plugin_worker;
int main (int argc, char* argv[])
{
    juce::String error;
    if (argc == 6 && juce::String (argv[1]) == "--peer")
    {
        SharedDataPlaneMapping peer;
        SharedMemoryNames names { argv[2], argv[3], argv[4], argv[5] };
        if (! peer.openWorker (names, error)) return 10;
        if (! peer.signalOutputReady() || peer.waitForInput (5000) != WaitResult::signalled) return 11;
        if (peer.dataPlane().getHeader()->latestOutputSequence.load (std::memory_order_acquire) != 42) return 12;
        peer.dataPlane().getHeader()->latestOutputSequence.store (84, std::memory_order_release);
        return peer.signalOutputReady() ? 0 : 13;
    }
    int failures = 0;
    const auto check = [&] (bool okay, const char* text)
    {
        std::cout << (okay ? "PASS " : "FAIL ") << text << " " << error << std::endl;
        if (! okay) ++failures;
        return okay;
    };
    const auto names = SharedMemoryNames::createUnique();
    const DataPlaneConfig config { 128, 2, 4, 32, 256 };
    SharedDataPlaneMapping host;
    if (! check (host.createHost (names, config, 1, error), "create mapping")) return 1;
    SharedDataPlaneMapping duplicate;
    check (! duplicate.createHost (names, config, 1, error), "refuse existing resources without deleting them");
    error.clear();
    check (host.waitForInput (5) == WaitResult::timedOut, "bounded idle timeout");
    check (host.signalInputReady() && host.signalInputReady(), "non-blocking wake publication");
    check (host.waitForInput (100) == WaitResult::signalled && host.waitForInput (0) == WaitResult::timedOut,
           "coalesce pending wakes");
    SharedDataPlaneMapping moved (std::move (host));
    check (! host.isOpen() && moved.isOpen(), "move transfers resource ownership");
    juce::ChildProcess child;
    juce::StringArray args { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
                             "--peer", names.mapping, names.inputReady, names.outputReady, names.controlPipe };
    if (check (child.start (args), "launch second process"))
    {
        check (moved.waitForOutput (5000) == WaitResult::signalled, "child attaches and wakes parent");
        moved.dataPlane().getHeader()->latestOutputSequence.store (42, std::memory_order_release);
        check (moved.signalInputReady(), "wake child");
        check (moved.waitForOutput (5000) == WaitResult::signalled
               && moved.dataPlane().getHeader()->latestOutputSequence.load (std::memory_order_acquire) == 84,
               "cross-process data publication");
        check (child.waitForProcessToFinish (5000) && child.getExitCode() == 0, "child exits cleanly");
        if (child.isRunning()) child.kill();
    }
    moved.close();
    check (! juce::File (names.inputReady).getParentDirectory().exists(), "private endpoint directory cleaned up");
    return failures ? 1 : 0;
}
