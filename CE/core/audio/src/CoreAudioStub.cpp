// CoreAudioStub.cpp — macOS: a system that says it is not there yet, so a program built for the Mac
// starts, lists no devices, and can fall back to the test system.

#include "Common.h"

namespace ca::detail
{

namespace
{
class CoreAudioStub final : public AudioSystem
{
public:
    std::string name() const override { return "CoreAudio"; }
    std::string unavailable() const override { return "CoreAudio is not available yet."; }
    std::vector<DeviceInfo> devices() override { return {}; }
    std::unique_ptr<AudioDevice> open (const AudioSetup&, std::string& error) override
    {
        error = unavailable();
        return nullptr;
    }
};
}

std::unique_ptr<AudioSystem> makeCoreAudioSystem() { return std::make_unique<CoreAudioStub>(); }

} // namespace ca::detail
