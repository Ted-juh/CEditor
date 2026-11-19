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

// Authoring preview uses the same renderer as an exported CEditor panel. Its controls
// address the rack through the panel's exported IDs. It has no physical MIDI connection.
class LayoutWindow final : public juce::DocumentWindow, private juce::Timer
{
public:
    LayoutWindow(const juce::var& doc,std::function<void(const juce::String&,float)> move,
                 std::function<juce::var()> read)
        : DocumentWindow("HoSTage · "+doc["name"].toString(),juce::Colour(0xff151a20),closeButton),
          devices(device::DeviceProfileService::RackPort{}),player({},&devices,doc),snapshot(std::move(read))
    {
        player.isSessionRestored=[] {return true;};
        player.onUiParamChange=std::move(move);
        player.onResyncRequest=[this] { previous.clear(); timerCallback(); };
        setUsingNativeTitleBar(true);
        setContentNonOwned(&player,false);
        setResizable(true,false);
        const auto area=juce::Desktop::getInstance().getDisplays().getTotalBounds(true);
        centreWithSize(juce::jmin(area.getWidth(),juce::jmax(320,(int)doc["width"])),
                       juce::jmin(area.getHeight(),juce::jmax(200,(int)doc["height"]+45)));
        setVisible(true);
        startTimerHz(8);
    }
    ~LayoutWindow() override {stopTimer();clearContentComponent();}
    void closeButtonPressed() override { stopTimer();setVisible(false); }
private:
    void timerCallback() override
    {
        const auto values=snapshot();
        if(!values.isObject()){closeButtonPressed();return;}
        for(const auto& row:values.getDynamicObject()->getProperties())
        {
            const auto id=row.name.toString();
            const float v=row.value;
            auto old=previous.find(id);
            if(old==previous.end() || old->second!=v) {previous[id]=v;player.pushParamToUi(id,v);}
        }
    }
    device::DeviceProfileService devices;
    PlayerHost player;
    std::function<juce::var()> snapshot;
    std::map<juce::String,float> previous;
};

void configureHardwarePanelWindow (InstrumentHostService::Options& options)
{
    auto layout=std::make_shared<std::unique_ptr<LayoutWindow>>();
    options.previewLayout=[layout](const juce::var& doc,auto move,auto read){
        *layout=std::make_unique<LayoutWindow>(doc,std::move(move),std::move(read));
    };
    options.closeLayout=[layout]{layout->reset();};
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
