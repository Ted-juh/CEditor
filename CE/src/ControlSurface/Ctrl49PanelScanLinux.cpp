// Developer lab. Each invocation owns a disposable VST3 instance and its X11 window.
#include "Ctrl49PanelScanReport.h"
#include "InstrumentHost/EditorSnapshot.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstplugview.h>
#include <pluginterfaces/vst/ivstunits.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>
#include <filesystem>
#include <iostream>

namespace juce
{
Steinberg::IPlugView* sectionLabView (AudioProcessorEditor&, unsigned long&);
Steinberg::Vst::IEditController* sectionLabController (AudioPluginInstance&, String&);
}

namespace scan = conspire::ctrl49::panelscan;
namespace snapshot = conspire::host::editorSnapshot;
namespace vst = Steinberg::Vst;
using namespace std::chrono_literals;

namespace
{
void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

std::string text (const vst::String128& value)
{
    std::array<juce::CharPointer_UTF16::CharType, 129> bounded {};
    std::copy_n (value, 128, bounded.begin());
    return juce::String (juce::CharPointer_UTF16 (bounded.data())).toStdString();
}

scan::Image pixels (const juce::Image& source)
{
    if (!source.isValid()) return {};
    scan::Image result (source.getWidth(), source.getHeight());
    juce::Image::BitmapData data (source, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < result.height; ++y)
    {
        auto* row = reinterpret_cast<const juce::PixelARGB*> (data.getLinePointer (y));
        for (int x = 0; x < result.width; ++x) result.at (x,y) = row[x].getInARGBMaskOrder();
    }
    return result;
}

void readControls (scan::Result& r, vst::IEditController& controller)
{
    std::vector<scan::Param> parameters;
    for (int i = 0; i < controller.getParameterCount(); ++i)
    {
        vst::ParameterInfo p {};
        if (controller.getParameterInfo (i, p) != Steinberg::kResultOk) continue;
        scan::Param param {p.id, text (p.title), text (p.shortTitle), text (p.units),
                           p.stepCount, p.defaultNormalizedValue, p.unitId, static_cast<uint32_t> (p.flags)};
        if (!scan::isControl (param)) continue;
        parameters.push_back (param);
        scan::Control c;
        c.param = param;
        c.value = controller.getParamNormalized (p.id);
        vst::String128 display {};
        if (controller.getParamStringByValue (p.id, c.value, display) == Steinberg::kResultOk)
            c.valueText = text (display);
        r.controls.push_back (std::move (c));
    }
    std::vector<scan::Unit> units;
    vst::IUnitInfo* info = nullptr;
    if (controller.queryInterface (vst::IUnitInfo_iid, reinterpret_cast<void**> (&info)) == Steinberg::kResultOk && info)
    {
        for (int i = 0; i < info->getUnitCount(); ++i)
        {
            vst::UnitInfo unit {};
            if (info->getUnitInfo (i, unit) == Steinberg::kResultOk)
                units.push_back ({unit.id, unit.parentUnitId, text (unit.name)});
        }
        info->release();
    }
    r.grouped = scan::groupSections (parameters, units);
    for (size_t s = 0; s < r.grouped.sections.size(); ++s)
        for (auto i : r.grouped.sections[s].members) r.controls[i].section = static_cast<int> (s);
}

void locateWithFinder (scan::Result& r, Steinberg::IPlugView& view)
{
    Steinberg::ViewRect size {};
    if (view.getSize (&size) != Steinberg::kResultOk
        || size.getWidth() != r.editorWidth || size.getHeight() != r.editorHeight) return;
    vst::IParameterFinder* finder = nullptr;
    if (view.queryInterface (vst::IParameterFinder_iid, reinterpret_cast<void**> (&finder)) != Steinberg::kResultOk || !finder) return;
    r.finder = true;
    constexpr int step = 4;
    scan::FinderGrid grid (r.editorWidth, r.editorHeight, step);
    for (int y = 0; y < grid.rows; ++y)
        for (int x = 0; x < grid.cols; ++x)
        {
            vst::ParamID id {};
            if (finder->findParameter (std::min (r.editorWidth-1, x*step+step/2),
                                       std::min (r.editorHeight-1, y*step+step/2), id) == Steinberg::kResultTrue)
                grid.at (x,y) = id;
        }
    finder->release();
    const auto boxes = scan::boxesFromFinder (grid);
    for (auto& c : r.controls)
        if (auto it = boxes.find (c.param.id); it != boxes.end())
        {
            c.box = it->second;
            c.how = "finder";
        }
}

void probeUnplaced (scan::Result& r, juce::AudioPluginInstance& plugin, unsigned long window)
{
    std::map<uint32_t, juce::HostedAudioProcessorParameter*> byId;
    for (auto* p : plugin.getParameters())
        if (auto* hosted = plugin.getHostedParameter (p->getParameterIndex()))
        {
            auto id = hosted->getParameterID();
            if (id.isNotEmpty() && id.containsOnly ("0123456789"))
                byId.emplace (static_cast<uint32_t> (id.getLargeIntValue()), hosted);
        }
    auto capture = [&] { return pixels (snapshot::captureX11Editor (static_cast<uint32_t> (window))); };
    auto usable = [&] (const scan::Image& i) { return i.width == r.editorWidth && i.height == r.editorHeight && !scan::isBlank (i); };
    scan::Mask noise (r.picture.pixels.size());
    for (int n = 0; n < 3; ++n)
    {
        pump (180);
        const auto still = capture();
        if (!usable (still)) return;
        scan::addInto (noise, scan::changedMask (r.picture, still));
    }
    noise = scan::grow (noise, r.editorWidth, r.editorHeight, scan::kNoiseGrow);
    juce::AudioBuffer<float> block (std::max ({2, plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels()}), 128);
    juce::MidiBuffer midi;
    auto move = [&] (juce::AudioProcessorParameter& p, float value)
    {
        p.setValueNotifyingHost (value);
        block.clear();
        midi.clear();
        plugin.processBlock (block, midi);
        pump (160);
    };
    const auto deadline = std::chrono::steady_clock::now() + 200s;
    for (size_t n = 0;; ++n)
    {
        bool found = false;
        for (const auto& group : r.grouped.sections)
        {
            if (n >= group.members.size()) continue;
            found = true;
            auto& c = r.controls[group.members[n]];
            if (c.box || !byId.count (c.param.id)) continue;
            if (std::chrono::steady_clock::now() >= deadline) { c.why = "probe time limit"; continue; }
            auto& p = *byId.at (c.param.id);
            const auto before = capture();
            if (!usable (before)) { c.why = "editor capture incomplete"; continue; }
            const float initial = p.getValue();
            scan::Mask changes (noise.size());
            bool valid = true;
            for (double value : scan::probeValues (initial))
            {
                move (p, static_cast<float> (value));
                const auto image = capture();
                if (!usable (image)) { valid = false; break; }
                scan::addInto (changes, scan::changedMask (before, image));
            }
            move (p, initial);
            const auto restored = capture();
            if (!valid || !usable (restored)) { c.why = "editor capture incomplete"; continue; }
            const auto returned = scan::without (scan::without (std::move (changes), noise), scan::changedMask (before, restored));
            const auto result = scan::classifyDiff (returned, r.editorWidth, r.editorHeight);
            if (result.result != scan::DiffResult::placed) { c.why = scan::diffResultName (result.result); continue; }
            c.box = result.box;
            if (scan::overlayFor (c.param, c.box) == scan::Overlay::knob)
                c.box = scan::squareAround (*c.box, r.editorWidth, r.editorHeight);
            c.how = "diff";
        }
        if (!found) break;
    }
}

void drawValue (juce::Graphics& g, const scan::Control& control, juce::Rectangle<float> box)
{
    if (!std::isfinite (control.value)) return;
    const float value = static_cast<float> (std::clamp (control.value, 0.0, 1.0));
    const auto centre = box.getCentre();
    switch (control.kind)
    {
        case scan::Overlay::knob:
        {
            const float radius = 0.44f * std::min (box.getWidth(), box.getHeight());
            if (control.colours)
            {
                g.setColour (juce::Colour (0xff000000u | control.colours->cap));
                g.fillEllipse (centre.x-radius, centre.y-radius, 2*radius, 2*radius);
                g.setColour (juce::Colour (0xff000000u | control.colours->pointer));
            }
            const auto angle = juce::degreesToRadians (-135.0f + 270.0f * value);
            g.drawLine ({centre, centre.getPointOnCircumference (radius, angle)}, 2.0f);
            break;
        }
        case scan::Overlay::vfader:
            g.drawLine (box.getX(), box.getBottom()-value*box.getHeight(), box.getRight(), box.getBottom()-value*box.getHeight(), 3);
            break;
        case scan::Overlay::hfader:
            g.drawLine (box.getX()+value*box.getWidth(), box.getY(), box.getX()+value*box.getWidth(), box.getBottom(), 3);
            break;
        case scan::Overlay::button:
            if (value >= 0.5f) g.fillEllipse (box.getRight()-7, box.getY()+2, 5, 5);
            break;
        case scan::Overlay::selector:
            g.drawFittedText (juce::String::fromUTF8 (control.valueText.c_str()), box.toNearestInt(),
                              juce::Justification::centredBottom, 1);
            break;
    }
}

bool writePages (const scan::Result& r, const juce::Image& artwork, const juce::File& directory, juce::var& report)
{
    int number = 0;
    for (size_t s = 0; s < r.pages.size(); ++s)
        for (size_t index = 0; index < r.pages[s].size(); ++index)
        {
            const auto& page = r.pages[s][index];
            const auto path = juce::String (++number) + ".png";
            auto section = report["sections"][static_cast<int> (s)];
            auto record = section["pages"][static_cast<int> (index)];
            auto* fields = record.getDynamicObject();
            juce::Array<juce::var> bindings;
            juce::Image image (juce::Image::RGB, scan::kScreenWidth, scan::kScreenHeight, true);
            juce::Graphics g (image);
            g.fillAll (juce::Colour (0xff14171b));
            g.setColour (juce::Colours::white);
            g.drawFittedText (juce::String::fromUTF8 (r.grouped.sections[s].name.c_str()), 6, 0, 468, scan::kTitleHeight, juce::Justification::centredLeft, 1);
            const auto missing = std::count_if (page.members.begin(), page.members.end(), [&] (auto i) { return !r.controls[i].box; });
            scan::Fit fit;
            if (page.box && artwork.isValid())
            {
                const auto& b = *page.box;
                fit = scan::fitInto (b.w, b.h, scan::pictureArea (missing > 0));
                g.drawImage (artwork, fit.at.x, fit.at.y, fit.at.w, fit.at.h, b.x, b.y, b.w, b.h);
                if (!snapshot::writePng (image, directory.getChildFile ("backgrounds/" + path))) return false;
                fields->setProperty ("background", "backgrounds/" + path);
            }
            int spare = 0;
            for (size_t k = 0; k < page.members.size(); ++k)
            {
                const auto& c = r.controls[page.members[k]];
                juce::DynamicObject::Ptr binding = new juce::DynamicObject();
                binding->setProperty ("id", static_cast<juce::int64> (c.param.id));
                binding->setProperty ("encoder", static_cast<int> (k) + 1);
                if (std::isfinite (c.value)) binding->setProperty ("initialValue", std::clamp (c.value, 0.0, 1.0));
                auto bindArea = [&] (juce::Rectangle<int> area)
                {
                    binding->setProperty ("screenBox", juce::Array<juce::var> {
                        area.getX(), area.getY(), area.getWidth(), area.getHeight()});
                };
                g.setColour (juce::Colours::cyan);
                if (c.box && page.box)
                {
                    juce::Rectangle<float> box (fit.at.x + (c.box->x-page.box->x)*fit.scale,
                        fit.at.y + (c.box->y-page.box->y)*fit.scale, c.box->w*fit.scale, c.box->h*fit.scale);
                    bindArea (box.getSmallestIntegerContainer().getIntersection (image.getBounds()));
                    drawValue (g, c, box);
                    g.setColour (juce::Colours::cyan);
                    g.drawRect (box, 1.5f);
                    auto badge = juce::Rectangle<int> (juce::jlimit (0, 460, juce::roundToInt (box.getX())),
                        juce::jlimit (scan::kTitleHeight, 252, juce::roundToInt (box.getY())), 20, 18);
                    g.fillRect (badge);
                    g.setColour (juce::Colours::black);
                    g.drawText (juce::String (int(k)+1), badge, juce::Justification::centred);
                }
                else
                {
                    const int cols = page.box ? int(missing) : 4;
                    const int w = scan::kScreenWidth / cols;
                    const int y = page.box ? scan::kScreenHeight-scan::kStripHeight : scan::kTitleHeight + (spare/cols)*85;
                    const juce::Rectangle<int> cell ((spare % cols) * w + 2, y, w - 4, 40);
                    bindArea (cell);
                    g.drawFittedText (juce::String (int(k)+1) + " " + juce::String::fromUTF8 (c.param.title.c_str()),
                                      cell, juce::Justification::centred, 2);
                    ++spare;
                }
                bindings.add (juce::var (binding.get()));
            }
            fields->setProperty ("bindings", bindings);
            fields->setProperty ("preview", "pages/" + path);
            if (!snapshot::writePng (image, directory.getChildFile ("pages/" + path))) return false;
        }
    return true;
}

int run (const juce::String& path, const juce::File& out, const juce::String& selected, bool diff)
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, path);
    const juce::PluginDescription* type = nullptr;
    for (auto* t : types)
        if ((selected.isEmpty() && types.size() == 1) || selected == t->createIdentifierString()) type = t;
    if (!type)
    {
        std::cerr << "Select one VST3 class from this bundle:\n";
        for (auto* t : types) std::cerr << t->createIdentifierString() << '\n';
        return 2;
    }
    juce::String error;
    auto plugin = format.createInstanceFromDescription (*type, 48000, 128, error);
    if (!plugin) { std::cerr << error << '\n'; return 2; }
    plugin->prepareToPlay (48000, 128);
    scan::Result r;
    juce::String classId;
    auto* controller = juce::sectionLabController (*plugin, classId);
    if (!controller) return 2;
    r.name = type->name.toStdString();
    r.vendor = type->manufacturerName.toStdString();
    r.classId = classId.toStdString();
    readControls (r, *controller);
    std::cout << r.name << ": " << r.controls.size() << " controls in " << r.grouped.sections.size()
              << " sections. Opening the editor." << std::endl;
    juce::Image artwork;
    if (std::unique_ptr<juce::AudioProcessorEditor> editor {plugin->createEditorIfNeeded()})
    {
        editor->addToDesktop (0);
        editor->setVisible (true);
        pump (1500);
        unsigned long window {};
        if (auto* view = juce::sectionLabView (*editor, window); view && window && window <= UINT32_MAX)
        {
            artwork = snapshot::captureX11Editor (static_cast<uint32_t> (window));
            r.picture = pixels (artwork);
            r.hasEditor = true;
            r.editorWidth = r.picture.width;
            r.editorHeight = r.picture.height;
            if (r.picture.valid())
            {
                r.capture = scan::CaptureWay::x11;
                locateWithFinder (r, *view);
                if (diff)
                {
                    std::cout << "Probing unplaced controls on the disposable instance." << std::endl;
                    probeUnplaced (r, *plugin, window);
                }
            }
        }
    }
    plugin->releaseResources();
    scan::finishPages (r);
    for (auto& c : r.controls)
        if (!c.box && c.why.empty())
            c.why = !r.picture.valid() ? "editor artwork unavailable"
                  : diff ? "no usable probe" : "no finder location; pixel probing was disabled";
    // Publish the inventory last. An interrupted run only leaves a partial lab directory.
    if (!std::filesystem::create_directory (out.getFullPathName().toStdString())) return 3;
    if (artwork.isValid() && !snapshot::writePng (artwork, out.getChildFile ("editor.png"))) return 3;
    auto report = juce::JSON::parse (juce::String::fromUTF8 (scan::jsonResult (r, path.toStdString()).c_str()));
    if (!report.isObject() || !writePages (r, artwork, out, report)) return 3;
    juce::TemporaryFile manifest (out.getChildFile ("scan.json"));
    if (!manifest.getFile().replaceWithText (juce::JSON::toString (report))
        || !manifest.overwriteTargetFileWithTemporary()) return 3;
    const auto placed = std::count_if (r.controls.begin(), r.controls.end(), [] (const auto& c) { return c.box.has_value(); });
    std::cout << placed << " of " << r.controls.size() << " controls placed. Report in " << out.getFullPathName() << std::endl;
    return 0;
}
}

int main (int argc, char** argv)
{
    if (argc < 3 || argc > 5)
    {
        std::cerr << "Usage: Ctrl49PanelScan PLUGIN.vst3 NEW_REPORT_DIRECTORY [--probe] [CLASS_IDENTIFIER]\n";
        return 2;
    }
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto out = cwd.getChildFile (argv[2]);
    if (out.exists() || !out.getParentDirectory().isDirectory()) { std::cerr << "Choose a new directory inside an existing folder.\n"; return 2; }
    bool diff = false;
    juce::String selection;
    for (int i=3; i<argc; ++i)
        if (juce::String (argv[i]) == "--probe") diff = true;
        else selection = argv[i];
    // Fork before JUCE opens a display or loads any vendor code. The parent can still
    // enforce the deadline if a call into the plug-in stops dispatching events.
    const pid_t child = fork();
    if (child < 0) { std::cerr << std::strerror (errno) << '\n'; return 3; }
    if (child == 0)
    {
        try { return run (cwd.getChildFile (argv[1]).getFullPathName(), out, selection, diff); }
        catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 3; }
    }

    const auto deadline = std::chrono::steady_clock::now() + 5min;
    int status = 0;
    for (;;)
    {
        const auto finished = waitpid (child, &status, WNOHANG);
        if (finished == child) break;
        if (finished < 0 && errno != EINTR) { std::cerr << std::strerror (errno) << '\n'; return 3; }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            kill (child, SIGKILL);
            while (waitpid (child, &status, 0) < 0 && errno == EINTR) {}
            std::cerr << "Panel scan timed out after five minutes.\n";
            return 124;
        }
        std::this_thread::sleep_for (100ms);
    }
    if (WIFEXITED (status)) return WEXITSTATUS (status);
    std::cerr << "The plug-in scan ended on signal " << WTERMSIG (status) << '\n';
    return 3;
}
