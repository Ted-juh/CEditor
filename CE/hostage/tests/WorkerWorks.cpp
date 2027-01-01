// The catalogue and the worker channel work: a catalogue of plug-ins is saved and read back, and
// one message crosses the control pipe and one block's signal the shared mapping, each way, with a
// thread playing the worker.
#include "ParameterGestures.h"
#include "PluginCatalog.h"
#include "PluginWorkerControlChannel.h"
#include "PluginWorkerSharedMemory.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <thread>
#include <string>

using namespace conspire::host;
using namespace conspire::host::plugin_worker;

namespace
{
int failures = 0;
void check (bool condition, const char* what)
{
    std::printf ("%s  %s\n", condition ? "ok  " : "FAIL", what);
    if (! condition) ++failures;
}

/** Names for a control pipe made without its mapping. On macOS the pipe lives in a folder of its
    own that the mapping makes, so here the test makes it, and takes it away again. */
struct PipeNames
{
    SharedMemoryNames names = SharedMemoryNames::createUnique();
    PipeNames()
    {
       #if defined (__APPLE__)
        std::error_code ignored;
        std::filesystem::create_directory (folder(), ignored);
        std::filesystem::permissions (folder(), std::filesystem::perms::owner_all, ignored);
       #endif
    }
    ~PipeNames()
    {
       #if defined (__APPLE__)
        std::error_code ignored;
        std::filesystem::remove_all (folder(), ignored);
       #endif
    }
    std::filesystem::path folder() const { return std::filesystem::path (names.controlPipe).parent_path(); }
};
}

int main()
{
    {
        ParameterGestures editor, proxy;
        editor.prepare (2);
        proxy.prepare (2);
        editor.mark (0, false);
        editor.mark (2, true);
        editor.mark (1, true);
        editor.mark (1, true);
        editor.mark (1, false);
        for (auto edge = editor.take (1); edge != ParameterGestures::none; edge = editor.take (1))
            proxy.mark (1, edge == ParameterGestures::began);
        check (proxy.take (1) == ParameterGestures::began && proxy.take (1) == ParameterGestures::ended
               && proxy.take (1) == ParameterGestures::none, "quick gesture survives both scans exactly once");
        check (editor.take (0) == ParameterGestures::none && editor.take (2) == ParameterGestures::none,
               "ignore unmatched ends and unknown parameters");
    }
    // -- the catalogue --------------------------------------------------------------------------
    {
        const auto folder = fs::temp_directory_path() / ("hostage-worker-test-" + cb::uuidHex());
        fs::create_directories (folder);
        const auto file = folder / "plugin-catalog.json";

        PluginClassRecord synth;
        synth.ceId = "VST3-stub-synth-1";
        synth.name = "Stub Synth";
        synth.vendor = "Stub Audio";
        synth.version = "1.2.3";
        synth.category = "Instrument";
        synth.isInstrument = true;
        synth.descriptionXml = "<PLUGIN name=\"Stub Synth\" isInstrument=\"1\"/>";
        PluginClassRecord verb = synth;
        verb.ceId = "VST3-stub-verb-1";
        verb.name = "Stub Verb";
        verb.category = "Fx";
        verb.isInstrument = false;

        PluginCatalog written;
        written.commitScanResult ({ "/plugins/Stub.vst3", "fp-1", { synth, verb } });
        check (written.saveTo (file), "the catalogue saves");

        PluginCatalog read;
        check (read.loadFrom (file), "the catalogue loads");
        const auto* module = read.findModule ("/plugins/Stub.vst3");
        check (module != nullptr && module->classes.size() == 2
                   && module->classes[0].name == "Stub Synth"
                   && module->classes[1].ceId == "VST3-stub-verb-1"
                   && module->classes[0].descriptionXml == synth.descriptionXml
                   && module->fingerprint == "fp-1",
               "the plug-ins come back as they were written");
        check (read.instrumentClasses().size() == 1 && read.effectClasses().size() == 1,
               "an instrument and an effect");
        // A scan that names the module with the other slash, or one at its end, names the same
        // module: it is not marked missing.
        read.markMissingExcept ({ "\\plugins\\Stub.vst3\\" });
        check (read.findModule ("/plugins/Stub.vst3") != nullptr && ! read.findModule ("/plugins/Stub.vst3")->missing,
               "a present module spelt another way is not marked missing");
        read.markMissingExcept ({ "/plugins/Other.vst3" });
        check (read.findModule ("/plugins/Stub.vst3")->missing, "and one that is not there is");
        std::error_code ignored;
        fs::remove_all (folder, ignored);
    }

    // -- the control pipe -----------------------------------------------------------------------
    {
        const auto names = SharedMemoryNames::createUnique();
        const PipeNames pipe;
        PluginWorkerControlChannel host;
        std::string error;
        check (host.createHost (pipe.names.controlPipe, error), "the host makes the control pipe");

        std::atomic<bool> done { false };
        std::thread worker ([&]
        {
            PluginWorkerControlChannel side;
            std::string workerError;
            if (! side.openWorker (pipe.names.controlPipe, workerError))
                return;
            const auto request = side.receive (5000);
            if (! request)
                return;
            auto reply = makeJsonMessage (MessageType::createReply, request.message.generation,
                                          request.message.requestId,
                                          cv::Value (cv::Object { { "ok", true }, { "name", "Stub Synth" } }));
            side.send (reply, 5000, workerError);
            // Held open until the host has read the reply.
            done.wait (false);
        });

        Message request;
        request.type = MessageType::getState;
        request.generation = 77;
        request.requestId = 5;
        request.payload = { 1, 2, 3 };
        check (host.send (request, 5000, error), "the host sends");
        const auto reply = host.receive (5000);
        bool polled = false;
        const auto cancelled = host.receive (3000, [&] { polled = true; return true; });
        check (! cancelled && polled, "cancel a blocked reply while the peer is still open");
        polled = false;
        request.payload.resize (1024 * 1024);
        check (! host.send (request, 3000, error, [&] { polled = true; return true; }) && polled,
               "cancel a blocked write while the peer is still open");
        done.store (true);
        done.notify_one();
        std::string jsonError;
        const auto json = reply ? decodeJsonPayload (reply.message, jsonError) : cv::Value();
        check (reply && reply.message.type == MessageType::createReply
                   && belongsToGeneration (reply.message, 77) && reply.message.requestId == 5
                   && textOf (prop (json, "name")) == "Stub Synth",
               "the worker's reply comes back whole");
        worker.join();

        {
            // A channel destroyed while another thread is still reading from it waits for that
            // read, as close() does: the pipe is not freed under it.
            const PipeNames shortLived;
            auto channel = std::make_unique<PluginWorkerControlChannel>();
            std::string ignored;
            channel->createHost (shortLived.names.controlPipe, ignored);
            std::atomic<bool> reading { false };
            std::thread reader ([&, raw = channel.get()]
            {
                reading.store (true);
                (void) raw->receive (400);   // nobody connects or writes: it waits its time out
            });
            while (! reading.load()) std::this_thread::yield();
            std::this_thread::sleep_for (std::chrono::milliseconds (50));
            const auto began = std::chrono::steady_clock::now();
            channel.reset();
            const auto waited = std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now() - began).count();
            check (waited >= 200, "a channel destroyed under a read waits for the read to end");
            reader.join();
        }

        // -- the shared mapping's signals ---------------------------------------------------------
        DataPlaneConfig config;
        config.maxFrames = 512;
        config.maxInputChannels = 2;
        config.maxOutputChannels = 2;
        config.maxParameterEvents = 64;
        config.maxMidiBytes = 1024;
        SharedDataPlaneMapping hostMapping, workerMapping;
        check (hostMapping.createHost (names, config, 77, error), "the host maps the data plane");
        if (! error.empty()) std::printf ("      %s\n", error.c_str());
        check (workerMapping.openWorker (names, error), "the worker maps it");
        std::thread audio ([&]
        {
            if (workerMapping.waitForInput (5000) == WaitResult::signalled)
                workerMapping.signalOutputReady();
        });
        hostMapping.signalInputReady();
        check (hostMapping.waitForOutput (5000) == WaitResult::signalled, "a block's signal goes there and back");
        audio.join();

        // The plug-in's latency, as the worker leaves it for the proxy (one more than the samples).
        check (hostMapping.dataPlane().getHeader()->pluginLatency.load() == 0, "no latency is reported before the worker says");
        workerMapping.dataPlane().getHeader()->pluginLatency.store (1 + 64);
        check (hostMapping.dataPlane().getHeader()->pluginLatency.load() == 65, "the worker's latency reaches the host's side");

        // The worker's side scribbles on the shared header, as a plug-in's wild write might. The
        // host's view keeps the sizes it was made with, and its blocks stay inside the mapping.
        const auto hostPlane = hostMapping.dataPlane();
        const auto* before = hostPlane.slot (1).getHeader();
        auto* shared = workerMapping.dataPlane().getHeader();
        shared->slotStride = 0x7fffffff;
        shared->config.maxFrames = 0x7fffffff;
        shared->config.maxInputChannels = 0x7fffffff;
        shared->config.maxMidiBytes = 0x7fffffff;
        const auto after = hostPlane.slot (1);
        check (after.getHeader() == before && hostPlane.config().maxFrames == 512
                   && after.inputChannel (2) == nullptr && after.inputMidiCapacity().size() == 1024
                   && reinterpret_cast<const std::byte*> (after.outputMidiCapacity().data()) + 1024
                          <= reinterpret_cast<const std::byte*> (hostPlane.getHeader()) + hostPlane.sizeBytes(),
               "a header the worker overwrote does not move or resize the host's blocks");
    }

    std::printf (failures == 0 ? "all passed\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
