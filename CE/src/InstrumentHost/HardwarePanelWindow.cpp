#include "HardwarePanelWindow.h"
#include "Player/PlayerHost.h"

namespace ceditor::host
{
namespace
{
class HardwarePanelWindow final : public juce::DocumentWindow
{
public:
    HardwarePanelWindow (const RackPart& part, device::DeviceProfileService::RackPort port)
        : DocumentWindow ("HoSTage · " + part.panelName, juce::Colour (0xff151a20), closeButton),
          devices (std::move (port))
    {
        auto document = juce::JSON::parse (part.panelDocument);
        if (!document["controls"].isArray()) { error = "The saved hardware panel is unreadable."; return; }
        if (part.panelProfileDocument.isNotEmpty())
        {
            if (!profileFile.getFile().replaceWithText (part.panelProfileDocument))
            { error = "Could not prepare the panel's device profile."; return; }
            const auto result = devices.loadProfileFromFile (profileFile.getFile());
            if (!(bool)result["ok"]) { error = result.getProperty ("error","Invalid device profile.").toString(); return; }
            if (const auto* required = document["requiredProfiles"].getArray())
                for (const auto& role : *required)
                    if (role["profileId"].toString().isNotEmpty() && role["profileId"] != result["id"])
                    { error = "This panel needs the device profile " + role["profileId"].toString(); return; }
        }
        else if (document["requiredProfiles"].size() > 0)
        { error = "Import the panel's device profile on this hardware part first."; return; }

        setUsingNativeTitleBar (true);
        player = std::make_unique<PlayerHost> (juce::File(), &devices, document);
        player->isSessionRestored = [] { return true; };
        setContentNonOwned (player.get(), false);
        setResizable (true, false);
        auto area = juce::Desktop::getInstance().getDisplays().getTotalBounds (true);
        const int width = juce::jmin (juce::jmax (320,(int) document["width"]), area.getWidth());
        const int height = juce::jmin (juce::jmax (200,(int)document["height"] + 45), area.getHeight());
        centreWithSize (width, height);
        setVisible (true);
    }
    ~HardwarePanelWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible (false); }
    juce::String error;
    juce::TemporaryFile profileFile { ".ceditor-device.json" };
    device::DeviceProfileService devices;
    std::unique_ptr<PlayerHost> player;
};
}

void configureHardwarePanelWindow (InstrumentHostService::Options& options)
{
    auto window = std::make_shared<std::unique_ptr<HardwarePanelWindow>>();
    options.panelWindow.open = [window] (const RackPart& part, const juce::MidiDeviceInfo& output,
        const juce::MidiDeviceInfo& input, std::function<bool (const juce::MidiMessage&)> send)
    {
        auto candidate = std::make_unique<HardwarePanelWindow> (part,
            device::DeviceProfileService::RackPort { output, input, std::move (send) });
        if (candidate->error.isNotEmpty()) return juce::Result::fail (candidate->error);
        *window = std::move (candidate);
        return juce::Result::ok();
    };
    options.panelWindow.close = [window] { window->reset(); };
    options.panelWindow.visible = [window] { return *window && (*window)->isVisible(); };
    options.panelWindow.receive = [window] (const juce::MidiMessage& msg)
    { if (*window && (*window)->isVisible()) (*window)->devices.receiveRackMidi (msg); };
}
}
