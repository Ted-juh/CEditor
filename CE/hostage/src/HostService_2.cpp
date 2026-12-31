// HostService_2.cpp — InstrumentHostService, range 2 of 8 (PORTING.md, "The ranges"): the old
// InstrumentHostService.cpp lines 3022–6042, handleCommand's groups E (parameters, gestures,
// control pages, slots and layouts, learn, Mackie section, favourites, host project, product
// build, creator licence), F (effects, insert lanes, layer groups, range capture, macros,
// modulation routes, MIDI LFOs, envelopes, MSEGs, random modulators) and G (buses, returns, sends,
// monitor pan, extra outs, hardware config, programs, patches, handshake).

#include "HostServiceAll.h"
#include <iterator>

#include <random>

namespace conspire::host
{

// The rack model's names this range uses unqualified, as the old .cpp did (HostForward.h brings
// in the rest).
using cr::LayerGroup;
using cr::LayerMember;
using cr::LayerRouter;
using cr::MidiLfoOutput;
using cr::MsegPoint;

namespace
{
/** A processor's host-visible parameters (ported: the old processor had getParameters(); ours are
    the processor's when it is also a cr::ParameterOwner, and none when it is not). */
std::vector<cr::Parameter*> processorParameters (cr::Processor* processor)
{
    if (auto* owner = dynamic_cast<cr::ParameterOwner*> (processor))
        return owner->getParameters();
    return {};
}
/** A whole number a layout gave, or -1 (the old reader took an int or an int64 and nothing else). */
int layoutIndex (const cv::Value& at) { return at.isInt() ? intOf (at) : -1; }

/** The keyboard screen's widgets as a page sent them, each made one the keyboard can draw (ported
    from the old RackModel.cpp's screenLayoutFromVar: the rack keeps the layout as a cv::Value now,
    so this range reads it here before it is kept). */
std::vector<ctrl49::LayoutWidget> screenLayoutFromVar (const cv::Value& layout)
{
    std::vector<ctrl49::LayoutWidget> out;
    const auto* widgets = arrayOf (prop (layout, "widgets"));
    if (widgets == nullptr)
        return out;
    for (const auto& w : *widgets)
    {
        ctrl49::WidgetKind kind = ctrl49::WidgetKind::dial;
        if (out.size() == ctrl49::kMaxLayoutWidgets
            || ! w.isObject() || ! ctrl49::widgetKindFromName (textOf (prop (w, "kind")), kind))
            continue;
        const auto& control = prop (w, "control");
        const auto& text = prop (w, "text");
        auto widget = ctrl49::sanitizedWidget (kind, doubleOf (prop (w, "x")), doubleOf (prop (w, "y")),
                                               doubleOf (prop (w, "w")), doubleOf (prop (w, "h")),
                                               textOf (prop (control, "kind")),
                                               layoutIndex (prop (control, "index")),
                                               text.isString() ? txt::fromCodePoints (txt::codePoints (text.asString()), 0, ctrl49::kMaxWidgetLabel)
                                                               : std::string());
        if (kind == ctrl49::WidgetKind::envelope)
            if (const auto* stages = arrayOf (prop (w, "controls")))
                for (std::size_t i = 0; i < std::min<std::size_t> (4, stages->size()); ++i)
                {
                    const auto& stage = (*stages)[i];
                    widget.stages[i] = ctrl49::sanitizedControl (textOf (prop (stage, "kind")),
                                                                 layoutIndex (prop (stage, "index")));
                }
        if (kind == ctrl49::WidgetKind::strip)
            ctrl49::setStripRun (widget, prop (w, "first").isNull() ? 1 : intOf (prop (w, "first")),
                                 prop (w, "count").isNull() ? ctrl49::kSwitchCount : intOf (prop (w, "count")));
        if (kind == ctrl49::WidgetKind::meter)
        {
            const auto& source = prop (w, "source");
            const auto at = layoutIndex (prop (source, "index"));
            if (textOf (prop (source, "kind")) == "part" && at >= 0 && at < ctrl49::kMaxMeterPart)
                widget.meterPart = at;
        }
        out.push_back (std::move (widget));
    }
    return out;
}

/** The widgets as the session keeps them (the old RackModel.cpp's screenLayoutToVar). No widgets
    is no layout: null, which the rack does not save, as the old page did not save an empty one. */
cv::Value screenLayoutToVar (const std::vector<ctrl49::LayoutWidget>& layout)
{
    if (layout.empty())
        return {};
    cv::Array widgets;
    for (const auto& w : layout)
    {
        cv::Object o;
        o.set ("kind", ctrl49::widgetKindName (w.kind));
        o.set ("x", w.x);
        o.set ("y", w.y);
        o.set ("w", w.w);
        o.set ("h", w.h);
        if (! w.controlKind.empty())
        {
            cv::Object c;
            c.set ("kind", w.controlKind);
            c.set ("index", w.controlIndex);
            o.set ("control", cv::Value (std::move (c)));
        }
        if (! w.text.empty())
            o.set ("text", w.text);
        if (w.kind == ctrl49::WidgetKind::envelope)
        {
            cv::Array stages;
            for (const auto& stage : w.stages)
            {
                if (stage.empty()) { stages.push_back (cv::Value()); continue; }
                cv::Object c;
                c.set ("kind", stage.kind);
                c.set ("index", stage.index);
                stages.push_back (cv::Value (std::move (c)));
            }
            o.set ("controls", cv::Value (std::move (stages)));
        }
        if (w.kind == ctrl49::WidgetKind::strip)
        {
            o.set ("first", w.stripFirst);
            o.set ("count", w.stripCount);
        }
        if (w.kind == ctrl49::WidgetKind::meter)
        {
            cv::Object source;
            source.set ("kind", w.meterPart >= 0 ? "part" : "master");
            if (w.meterPart >= 0) source.set ("index", w.meterPart);
            o.set ("source", cv::Value (std::move (source)));
        }
        widgets.push_back (cv::Value (std::move (o)));
    }
    cv::Object out;
    out.set ("version", (int) ctrl49::kLayoutVersion);
    out.set ("widgets", cv::Value (std::move (widgets)));
    return cv::Value (std::move (out));
}
/** Reads, mutates and atomically replaces one shared JSON object under process-wide locks.
    Missing files start as an empty object; malformed files are refused and left untouched.
    (ported: the old SharedJsonFile.h. The lock's name hashes the path with FNV-1a, as the
    hardware claim lock's does; the file is written pretty-printed, two spaces.) */
bool updateSharedJsonObject (const fs::path& file, const std::function<void (cv::Object&)>& mutation)
{
    static std::mutex inProcessMutex;
    const std::scoped_lock inProcessGuard (inProcessMutex);

    auto path = pathText (file);
   #if defined (_WIN32)
    path = txt::toLowerCase (path);
   #endif
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : path) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
    cb::ProcessLock lock ("CONspireJson-" + txt::toHexString (static_cast<long long> (hash)));
    if (! lock.enter (1000))
        return false;

    cv::Value root;
    if (fileExists (file))
    {
        const auto text = loadFileAsString (file);
        if (text.empty())
            return false;
        try { root = cv::parse (text); }
        catch (const std::exception&) { return false; }
        if (! root.isObject())
            return false;
    }
    else
    {
        root = cv::Object();
    }

    mutation (root.asObject());
    cv::WriteOptions options;
    options.pretty = true;
    options.nonFinite = cv::WriteOptions::NonFinite::null;
    std::string text;
    try { text = cv::write (root, options); }
    catch (const std::exception&) { return false; }
    return writeTextAtomically (file, text);
}
/** A fresh seed for a random modulator, 1..0x7ffffffe (the old system random's nextInt
    (0x7ffffffe) + 1; ours is a generator seeded once from the system's entropy). */
int freshRandomSeed()
{
    static std::mt19937 generator { std::random_device{}() };
    return std::uniform_int_distribution<int> (1, 0x7ffffffe) (generator);
}
/** The bytes a list of MIDI messages holds, for sizing a cr::MidiEvents to carry them. */
int totalBytes (const std::vector<cm::MidiMessage>& messages)
{
    int total = 0;
    for (const auto& message : messages)
        total += message.getRawDataSize();
    return total;
}
} // namespace

bool InstrumentHostService::handleParameterCommands (const std::string& cmd, const cv::Value& payload)
{

    if (cmd == "getParameters")
    {
        const auto partId = textOf (prop (payload, "partId"));
        parametersShownFor = partId;
        const auto it = partParameters.find (partId);
        const auto* part = rack->getPerformance().findPart (partId);
        if (it == partParameters.end() && part == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return true;
        }

        std::vector<cv::Value> parameters;
        if (it != partParameters.end())
        {
            const auto processorParams = processorParameters (targetProcessor (partId));
            for (const auto& d : it->second.inventory->descriptors)
            {
                // ported: the old processor always had the index its inventory named; ours
                // answers none when it is not a cr::ParameterOwner, and such a row is skipped.
                if (! isPositiveAndBelow (d.index, processorParams.size()))
                    continue;
                auto* parameter = processorParams[(std::size_t) d.index];
                cv::Object obj;
                obj.set ("id",           d.definitionId);
                obj.set ("index",        d.index);
                obj.set ("name",         d.name);
                obj.set ("label",        d.label);
                obj.set ("group",        d.group);
                obj.set ("value",        parameter->getValue());
                obj.set ("text",         parameter->getCurrentValueAsText());
                obj.set ("defaultValue", d.defaultValue);
                obj.set ("numSteps",     d.numSteps);
                obj.set ("discrete",     d.discrete);
                // For a small discrete set, the label of every position — what turns 0/1/2
                // into Saw/Square/Sine on a segmented control. Larger sets keep the payload
                // lean and step through texts live instead.
                if (d.discrete && d.numSteps > 1 && d.numSteps <= 16)
                {
                    std::vector<cv::Value> texts;
                    for (int stepIndex = 0; stepIndex < d.numSteps; ++stepIndex)
                        texts.push_back (parameter->getText (
                            (float) stepIndex / (float) (d.numSteps - 1), 64));
                    obj.set ("valueTexts", texts);
                }
                obj.set ("boolean",      d.boolean);
                obj.set ("automatable",  d.automatable);
                obj.set ("meta",         d.metaParameter);
                parameters.push_back (cv::Value (obj));
            }
        }

        // A rack part also answers with its mixer addresses — level, pan, one send per
        // return — so pages, macros and hardware reach the mixer through the same registry
        // the plug-in rows use. An empty or hardware part has exactly these.
        if (part != nullptr)
        {
            StringList ids { "@gain", "@pan" };
            if (cl::hasPro (entitlements().edition))
            {
                ids.push_back("@mute");ids.push_back("@solo");ids.push_back("@listen");
                if(part->liveInput) ids.push_back("@trim");
                for(const auto& fx:part->effects) {ids.push_back("@bypass:"+fx.effectId);ids.push_back("@wet:"+fx.effectId);}
            }
            for (const auto& chain : rack->getPerformance().returns)
                ids.push_back ("@send:" + chain.returnId);
            // And its morph, when it has one: the whole point of the pair is that a macro
            // or a knob can ride it, and this list is where both go shopping.
            if (part->hasMorph())
                ids.push_back ("@morph");
            // And each MIDI module's Amount, so a knob can ride "how much strum" live.
            for (const auto& slot : part->midiChain)
                if (perf::MidiSlot::hasAmount (slot.type))
                    ids.push_back ("@amount:" + slot.slotId);

            if (const auto* profile=pageProfile(partId))
                for(const auto& row:profile->inventory.descriptors) ids.push_back(row.definitionId);
            for (const auto& id : ids)
            {
                cv::Object obj;
                obj.set ("id",           id);
                obj.set ("index",        -1);
                obj.set ("name",         virtualParameterName (partId, id));
                obj.set ("label",        std::string());
                obj.set ("group",        txt::startsWith (id, "@device:") ? textOf (prop (profileControl(partId,id)->definition, "group"))
                                                  : id == "@morph" ? "Morph"
                                                  : txt::startsWith (id, "@amount:") ? "MIDI modules" : "Mixer");
                obj.set ("value",        virtualParameterValue (partId, id));
                obj.set ("text",         virtualParameterText (partId, id));
                obj.set ("defaultValue", virtualParameterDefault (partId,id));
                const bool toggle = id == "@mute" || id == "@solo" || id == "@listen" || txt::startsWith (id, "@bypass:");
                obj.set ("numSteps",     toggle ? 2 : 0);
                obj.set ("discrete",     toggle);
                obj.set ("boolean",      toggle);
                obj.set ("automatable",  true);
                obj.set ("meta",         false);
                parameters.push_back (cv::Value (obj));
            }
        }

        std::vector<cv::Value> warnings;
        if (it != partParameters.end())
            for (const auto& w : it->second.inventory->warnings)
                warnings.push_back (w);

        loadParameterFavourites();
        std::vector<cv::Value> favourites;
        if (const auto found = parameterFavourites.find (targetClassCeId (partId));
            found != parameterFavourites.end())
            for (const auto& id : found->second)
                favourites.push_back (id);

        cv::Object root;
        root.set ("partId", partId);
        root.set ("parameters", parameters);
        root.set ("warnings", warnings);
        root.set ("favourites", favourites);
        // What was last reached for in the plug-in's own window, so the list can offer it
        // before anybody types. Carried here as well as on the change events, because opening
        // the list is exactly when you want yesterday's shortlist.
        std::vector<cv::Value> touchedVars;
        if (const auto found = touchedParametersByTarget.find (partId);
            found != touchedParametersByTarget.end())
            for (const auto& id : found->second)
                touchedVars.push_back (id);
        root.set ("touched", touchedVars);
        if (options.emit != nullptr)
            options.emit ("instrumentHostParameters", cv::Value (root));
        return true;
    }

    if (cmd == "setParameter" || cmd == "resetParameter"
        || cmd == "beginParameterGesture" || cmd == "endParameterGesture")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto id = textOf (prop (payload, "id"));

        if (isVirtualParameterId (id))
        {
            if (! virtualParameterExists (partId, id))
            {
                emitError ("Unknown parameter " + id + " on that part.");
                return true;
            }

            // A mixer value has no plug-in host to notify, but begin still samples the value
            // for the gesture recorder so the curve starts where the hand picked it up.
            if (cmd == "setParameter")
            {
                writeTargetBaseValue (partId, id, clampTo (0.0f, 1.0f,
                                      (float) doubleOf (propOr (payload, "value", 0.0))));
                recordGestureValue (partId, id, virtualParameterValue (partId, id));
            }
            else if (cmd == "resetParameter")
            {
                writeTargetBaseValue (partId, id, virtualParameterDefault (partId,id));
                recordGestureValue (partId, id, virtualParameterValue (partId, id));
            }
            else if (cmd == "beginParameterGesture")
            {
                recordGestureValue (partId, id, virtualParameterValue (partId, id), false);
                return true;
            }
            else
                return true;

            savePerformance();
            emitState();
            return true;
        }

        auto* parameter = resolveParameter (partId, id);
        if (parameter == nullptr)
        {
            // A stale binding or a wrong-instance command is refused, never routed to some
            // other parameter index (baseline §18.4.5).
            emitError ("Unknown parameter " + id + " on that part.");
            return true;
        }

        if (cmd == "setParameter")
        {
            writeTargetBaseValue (partId, id,
                                  clampTo (0.0f, 1.0f,
                                                (float) doubleOf (propOr (payload, "value", 0.0))));
            recordGestureValue (partId, id, parameter->getValue());
        }
        else if (cmd == "resetParameter")
        {
            writeTargetBaseValue (partId, id, parameter->getDefaultValue());
            recordGestureValue (partId, id, parameter->getValue());
        }
        else if (cmd == "beginParameterGesture")
        {
            parameter->beginChangeGesture();
            recordGestureValue (partId, id, parameter->getValue(), false);
        }
        else
        {
            parameter->endChangeGesture();
            for (const auto& route : rack->getPerformance().modulationRoutes)
                if (route.targetId == partId && route.parameterId == id)
                {
                    savePerformance();
                    emitState();
                    break;
                }
        }
        return true;
    }

    if (cmd == "setParameterText")
    {
        // Typed entry: "440", "-12 dB", "Sine" — the PLUG-IN parses its own text, because
        // only it knows what its numbers mean. getValueForText is part of the parameter
        // contract; a parameter that cannot parse simply lands where it lands, exactly as
        // it would in any DAW's typed-entry field.
        const auto partId = textOf (prop (payload, "partId"));
        const auto id = textOf (prop (payload, "id"));
        const auto text = txt::trim (textOf (prop (payload, "text")));

        if (isVirtualParameterId (id))
        {
            // Virtual addresses are plain 0..1 numbers; parse locally and refuse nonsense.
            if (! virtualParameterExists (partId, id))
            {
                emitError ("Unknown parameter " + id + " on that part.");
                return true;
            }
            if (! txt::containsAnyOf (text, "0123456789"))
            {
                emitError ("Not a number: " + text);
                return true;
            }
            writeTargetBaseValue (partId, id, clampTo (0.0f, 1.0f, (float) txt::doubleValue (text)));
            recordGestureValue (partId, id, virtualParameterValue (partId, id));
            savePerformance();
            emitState();
            return true;
        }

        auto* parameter = resolveParameter (partId, id);
        if (parameter == nullptr)
        {
            emitError ("Unknown parameter " + id + " on that part.");
            return true;
        }

        parameter->beginChangeGesture();
        writeTargetBaseValue (partId, id,
                              clampTo (0.0f, 1.0f, parameter->getValueForText (text)));
        recordGestureValue (partId, id, parameter->getValue());
        parameter->endChangeGesture();
        for (const auto& route : rack->getPerformance().modulationRoutes)
            if (route.targetId == partId && route.parameterId == id)
            {
                savePerformance();
                emitState();
                break;
            }
        return true;
    }

    if (cmd == "getTouchedPageCandidates" || cmd == "createTouchedPage")
    {
        touchedPageCommand(cmd,payload);
        return true;
    }
    if (cmd == "swapSurfaceAssignments")
    {
        auto& model=const_cast<Performance&>(rack->getPerformance());
        const auto pageId=textOf (prop (payload, "pageId")), source=textOf (prop (payload, "source"));
        auto* page=model.findPage(pageId);
        auto* first=page?page->findSlot(source):nullptr;
        if (!first || (first->binding.isEmpty() && sizeOf (first->commandSteps)==0)) return true;
        const auto kind=textOf (prop (payload, "kind"));
        const auto index=intOf (prop (payload, "index")), layer=intOf (prop (payload, "layer"));
        auto* second=page->findSurfaceSlot(kind,index,layer);
        const auto runsSteps=[](const std::string& k){return k=="pad"||k=="switch";};
        if ((sizeOf (first->commandSteps) && !runsSteps(kind)) || (second && sizeOf (second->commandSteps) && !runsSteps(first->kind)))
        {emitError("A command sequence needs a pad or a switch.");return true;}
        auto dest=rack->ensureSurfaceSlot(pageId,kind,index,layer);
        if (dest.empty() || dest==source) return true;
        first=page->findSlot(source);second=page->findSlot(dest);
        std::swap(first->binding,second->binding);
        std::swap(first->commandSteps,second->commandSteps);
        std::swap(first->latched,second->latched);
        if(first->kind=="pad" && second->kind=="pad") std::swap(first->colour,second->colour);
        midiPickups.erase({pageId,source});
        midiPickups.erase({pageId,dest});
        savePerformance();emitState();return true;
    }
    if (cmd == "previewControlPageCopy") { reviewPageCopy(payload);return true; }
    if (cmd == "copyControlPage") { finishPageCopy(payload);return true; }
    if (cmd == "addControlPage")
    {
        const auto name = txt::trim (textOf (prop (payload, "name")));
        const auto addedPage = rack->addControlPage (! name.empty() ? name
                                               : "Surface - " + std::to_string (rack->getPerformance().pages.size() + 1),
                             boolOf (propOr (payload, "envelopeLayout", false)));
        if (boolOf (propOr (payload, "envelopeLayout", false)))
        {
            cv::Object show;
            show.set ("cmd", "showControlPage");
            show.set ("pageId", addedPage);
            handleCommand (cv::Value (show));
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeControlPage" || cmd == "renameControlPage")
    {
        const auto pageId = textOf (prop (payload, "pageId"));
        const bool removingActive=cmd=="removeControlPage" && (currentSurfacePageId==pageId || requestedSurfacePageId==pageId);
        const auto ok = cmd == "removeControlPage"
                          ? rack->removeControlPage (pageId)
                          : rack->renameControlPage (pageId, txt::trim (textOf (prop (payload, "name"))));
        if (! ok)
        {
            emitError ("Unknown control page.");
            return true;
        }
        if(removingActive)
        {
            const auto& pages=rack->getPerformance().pages;
            currentSurfacePageId=pages.empty() ? std::string{} : pages[0].pageId;
            requestedSurfacePageId=currentSurfacePageId;
            requestedSurfaceStagePage=pages.empty() ? "rack" : "";
        }
        savePerformance();
        emitState();
        return true;
    }

    // Where a page's widgets sit on the keyboard's screen. The layout is made one the keyboard can
    // draw before it is kept, so a hand-written or older one cannot put a widget off the screen; a
    // layout with no widgets puts the page back on the standard screen.
    if (cmd == "setScreenLayout")
    {
        auto* page = const_cast<Performance&> (rack->getPerformance()).findPage (textOf (prop (payload, "pageId")));
        if (page == nullptr)
        {
            emitError ("Unknown control page.");
            return true;
        }
        page->screenLayout = screenLayoutToVar (screenLayoutFromVar (prop (payload, "layout")));
        savePerformance();
        emitState();
        return true;
    }

    // Every other page gets this page's eight switches: what each does on a short press, a page
    // to go to most often. A switch this page leaves free is cleared on the others too, so the
    // strip of switches is the same wherever you are; each page can change its own afterwards.
    if (cmd == "copySwitchesToAllPages")
    {
        auto& model = const_cast<Performance&> (rack->getPerformance());
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto* source = model.findPage (pageId);
        if (source == nullptr)
        {
            emitError ("Unknown control page.");
            return true;
        }
        std::array<ControlSlot, 8> from;
        std::array<bool, 8> used {};
        for (int index = 1; index <= 8; ++index)
            if (const auto* slot = source->findSurfaceSlot ("switch", index, 0);
                slot != nullptr && (! slot->binding.isEmpty() || sizeOf (slot->commandSteps) > 0))
            {
                from[(size_t) index - 1] = *slot;
                used[(size_t) index - 1] = true;
            }
        for (auto& page : model.pages)
        {
            if (page.pageId == pageId)
                continue;
            for (int index = 1; index <= 8; ++index)
            {
                auto* to = page.findSurfaceSlot ("switch", index, 0);
                if (to == nullptr && used[(size_t) index - 1])
                    to = page.findSlot (rack->ensureSurfaceSlot (page.pageId, "switch", index, 0));
                if (to == nullptr)
                    continue;
                const auto& copy = from[(size_t) index - 1];
                to->binding = used[(size_t) index - 1] ? copy.binding : ControlBinding {};
                to->commandSteps = used[(size_t) index - 1] ? copy.commandSteps : cv::Value();
                to->latched = false;
            }
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "assignControlSlot")
    {
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto slotId = textOf (prop (payload, "slotId"));
        const auto partId = textOf (prop (payload, "partId"));   // any target id
        const auto parameterId = textOf (prop (payload, "parameterId"));

        if (! targetParameterExists (partId, parameterId))
        {
            // Assignment needs the live address: for a plug-in parameter the registry proves
            // the id and whose class the binding captures; for a virtual one the rack itself
            // does. Parts, effects, mixer values and macros alike.
            emitError ("Unknown parameter " + parameterId + " on that target.");
            return true;
        }

        ControlBinding binding;
        binding.partId = partId;
        binding.pluginCeId = targetClassCeId (partId);
        binding.parameterId = parameterId;

        if (! rack->setSlotBinding (pageId, slotId, std::move (binding)))
        {
            emitError ("Unknown control slot.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "assignSurfaceControl" || cmd == "learnSurfaceControl")
    {
        // The drawing's own commands: name the control, not the slot. A fader or a pad gets
        // its slot minted here the first time; from then on it is an ordinary slot and
        // everything that works on one — options, clear, learn, value — works on it.
        auto pageId = textOf (prop (payload, "pageId"));
        const auto kind = textOf (prop (payload, "kind"));
        const auto index = intOf (propOr (payload, "index", -1));

        // No page yet is not a reason to refuse a drop on the drawing: the first thing put
        // on the surface mints the page it lands on, as quickLearnParameter mints one when
        // every slot is taken. Named for where it came from, so it reads as what it is.
        if (pageId.empty() && rack->getPerformance().pages.empty())
        {
            cv::Object mint;
            mint.set ("cmd", "addControlPage");
            handleCommand (cv::Value (mint));
        }
        if (pageId.empty() && ! rack->getPerformance().pages.empty())
            pageId = rack->getPerformance().pages[0].pageId;

        // A pad lands on the layer the drawing names, or else on the one it is playing: what
        // you see on the pad is what you assign to.
        // Anything but a pad naming a layer above the first is refused by ensureSurfaceSlot.
        int layer = 0;
        if (hasProp (payload, "layer"))
            layer = intOf (propOr (payload, "layer", 0));
        else if (const auto* page = rack->getPerformance().findPage (pageId))
            layer = kind == "pad"   ? page->activePadLayer (index)
                  : kind == "fader" ? page->faderLayers.active : 0;

        const auto slotId = rack->ensureSurfaceSlot (pageId, kind, index, layer);
        if (slotId.empty())
        {
            emitError (rack->getPerformance().findPage (pageId) == nullptr
                         ? "Unknown control page."
                         : "CONspire does not address that control (" + kind + " "
                             + std::to_string (index) + ").");
            return true;
        }

        cv::Object forwarded;
        forwarded.set ("cmd", cmd == "assignSurfaceControl" ? "assignControlSlot"
                                                                      : "learnControlSlotMidi");
        forwarded.set ("pageId", pageId);
        forwarded.set ("slotId", slotId);
        forwarded.set ("partId", prop (payload, "partId"));
        forwarded.set ("parameterId", prop (payload, "parameterId"));
        handleCommand (cv::Value (forwarded));
        refreshSlotNoteListening();
        return true;
    }

    if (cmd == "quickLearnParameter")
    {
        // The two-click knob: find this parameter a slot (first empty anywhere, or a fresh
        // "MIDI" page when every slot is taken), bind it, and arm MIDI learn on that slot —
        // one gesture from "I found the parameter" to "wiggle the knob you want". Atomic
        // here because the web cannot chain create-assign-arm across async state pushes.
        const auto partId = textOf (prop (payload, "partId"));
        const auto parameterId = textOf (prop (payload, "parameterId"));

        if (! targetParameterExists (partId, parameterId))
        {
            emitError ("Unknown parameter " + parameterId + " on that target.");
            return true;
        }

        const auto gesture = textOf (prop (payload, "gesture"));
        const bool stomp = gesture == "stomp" && txt::startsWith (parameterId, "@bypass:");
        const bool effectThrow = gesture == "throw" && txt::startsWith (parameterId, "@send:");
        if (! gesture.empty() && !requireFeature (cl::Feature::advancedRouting)) return true;
        if (! gesture.empty() && !stomp && !effectThrow)
        { emitError ("Unsupported hardware gesture for this target."); return true; }

        drainControllerEvents(); // deliver earlier inputs to their current bindings before arming
        std::string pageId, slotId;
        for (const auto& page : rack->getPerformance().pages)
        {
            for (const auto& slot : page.slots)
                if (slot.binding.isEmpty() && slot.midiCc < 0 && slot.midiNote < 0
                    && sizeOf (slot.commandSteps) == 0)
                {
                    pageId = page.pageId;
                    slotId = slot.slotId;
                    break;
                }
            if (! slotId.empty())
                break;
        }
        if (slotId.empty())
        {
            pageId = rack->addControlPage ("MIDI");
            slotId = "s1";
        }

        ControlBinding binding;
        binding.partId = partId;
        binding.pluginCeId = targetClassCeId (partId);
        binding.parameterId = parameterId;
        binding.toggle = stomp;
        if (effectThrow) binding.rangeMax = 0.5f; // unity send on press, silence on release
        if (!rack->setSlotBinding (pageId, slotId, std::move (binding)))
        { emitError ("There is no free MIDI assignment slot."); return true; }
        if (stomp || effectThrow)
            rack->setSlotMidiOptions (pageId, slotId, false, false, 0);
        if (stomp) rack->setSlotLatched (pageId, slotId, virtualParameterValue(partId,parameterId) >= 0.5f);

        midiLearnPageId = pageId;
        midiLearnSlotId = slotId;
        refreshSlotNoteListening();
        savePerformance();
        emitState();
        emitMidiLearn (true, pageId, slotId, -1, 0);
        return true;
    }

    if (cmd == "generateControlPages")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto it = partParameters.find (partId);
        const auto* part = rack->getPerformance().findPart (partId);
        const auto* profile=pageProfile(partId);
        if ((!profile && it == partParameters.end()) || part == nullptr)
        {
            emitError ("That part has no instrument loaded.");
            return true;
        }

        auto generated = generateControlPages (partId, part->pluginCeId,
                                               profile ? part->panelProfileName : part->pluginName,
                                               profile ? profile->inventory : *it->second.inventory);
        if (generated.empty())
        {
            emitError ("This instrument exposes nothing suitable for automatic pages.");
            emitState();
            return true;
        }

        // Regeneration replaces exactly this part's generated pages; user-authored pages
        // and other parts' generated pages are never touched (baseline §18.5.7).
        for (auto i = std::ssize (rack->getPerformance().pages); --i >= 0;)
        {
            const auto& page = rack->getPerformance().pages[i];
            if (page.generated && page.generatedForPartId == partId)
                rack->removeControlPage (page.pageId);
        }

        for (auto& page : generated)
            rack->adoptControlPage (std::move (page));

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "clearControlSlot")
    {
        if (! rack->setSlotBinding (textOf (prop (payload, "pageId")),
                                   textOf (prop (payload, "slotId")), {}))
        {
            emitError ("Unknown control slot.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setControlSlotOptions")
    {
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto slotId = textOf (prop (payload, "slotId"));
        const auto* page = rack->getPerformance().findPage (pageId);
        const auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
        if (slot == nullptr)
        {
            emitError ("Unknown control slot.");
            return true;
        }

        auto binding = slot->binding;   // absent fields keep their value, like setPartMixer
        const auto* fields = objectOf (payload);
        if (fields != nullptr)
        {
            if (fields->contains ("rangeMin")) binding.rangeMin = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "rangeMin")));
            if (fields->contains ("rangeMax")) binding.rangeMax = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "rangeMax")));
            if (fields->contains ("inverted")) binding.inverted = boolOf (prop (payload, "inverted"));
            if (fields->contains ("bipolar"))  binding.bipolar  = boolOf (prop (payload, "bipolar"));
            if (fields->contains ("toggle"))   binding.toggle   = boolOf (prop (payload, "toggle"));
            if (fields->contains ("steps"))    binding.steps    = clampTo (0, 128, intOf (prop (payload, "steps")));
            if (fields->contains ("label"))    binding.label    = txt::trim (textOf (prop (payload, "label")));
        }

        const bool pickup = boolOf (propOr (payload, "midiPickup", slot->midiPickup));
        const bool relative = boolOf (propOr (payload, "midiRelative", slot->midiRelative));
        const int relativeFormat = clampTo (0, 2, intOf (propOr (payload, "midiRelativeFormat",
                                                                               slot->midiRelativeFormat)));
        const int colour = intOf (propOr (payload, "colour", slot->colour));
        rack->setSlotBinding (pageId, slotId, std::move (binding));
        rack->setSlotMidiOptions (pageId, slotId, pickup, relative, relativeFormat);
        rack->setSlotColour (pageId, slotId, colour);
        midiPickups.erase ({ pageId, slotId });
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setFaderLayers" || cmd == "setFaderActiveLayer")
    {
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto ok = cmd == "setFaderLayers"
                          ? rack->setFaderLayerCount (pageId, intOf (propOr (payload, "count", 1)))
                          : rack->setActiveFaderLayer (pageId, intOf (propOr (payload, "layer", 0)));
        if (! ok)
        {
            emitError (rack->getPerformance().findPage (pageId) == nullptr
                         ? "Unknown control page." : "The faders have no such layer.");
            return true;
        }
        surfaceLayerChanged (pageId);
        return true;
    }

    if (cmd == "setMackieSection")
    {
        mackieSection.store (boolOf (propOr (payload, "enabled", true)));
        {
            // Whatever was decoded under the old setting is not what anybody meant now.
            const std::scoped_lock lock (midiActivityLock);
            pendingMackie.clear();
        }
        faderPickups = {};
        if (! saveMackieSection())
            emitError ("Could not save the Mackie section setting.");
        emitAudioDevices();
        return true;
    }

    if (cmd == "setPadLayers" || cmd == "setPadActiveLayer")
    {
        // A pad's layers (ControlPage::padLayers): how many it cycles through, and which one it
        // plays. The hardware steps the same state with a long press on the pad's button.
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto index = intOf (propOr (payload, "index", -1));
        const auto ok = cmd == "setPadLayers"
                          ? rack->setPadLayerCount (pageId, index, intOf (propOr (payload, "count", 1)))
                          : rack->setActivePadLayer (pageId, index, intOf (propOr (payload, "layer", 0)));
        if (! ok)
        {
            emitError (rack->getPerformance().findPage (pageId) == nullptr
                         ? "Unknown control page." : "That pad has no such layer.");
            return true;
        }
        surfaceLayerChanged (pageId);
        return true;
    }

    if (cmd == "setControlSlotValue")
    {
        const auto* page = rack->getPerformance().findPage (textOf (prop (payload, "pageId")));
        const auto* slot = page != nullptr
                             ? page->findSlot (textOf (prop (payload, "slotId")))
                             : nullptr;
        if (slot == nullptr || slot->binding.isEmpty())
        {
            emitError ("That control slot is not assigned.");
            return true;
        }
        if (! bindingResolves (slot->binding))
        {
            // The unresolved case, refused rather than retargeted (baseline §18.4.7): the
            // part no longer carries what this slot was assigned against.
            emitError ("That control slot's binding is unresolved.");
            return true;
        }

        const auto position = clampTo (0.0f, 1.0f, (float) doubleOf (propOr (payload, "value", 0.0)));
        const auto mapped = writeMappedBinding (slot->binding, position);
        recordGestureValue (slot->binding.partId, slot->binding.parameterId, mapped);

        // A virtual write changed the manifest itself (a fader, a send, a macro), so it
        // persists and re-announces; a plug-in write is captured by the next save as ever.
        if (isVirtualParameterId (slot->binding.parameterId))
        {
            savePerformance();
            emitState();
        }
        return true;
    }

    // Learn a PARAMETER rather than a controller: arm a slot, then move the control in the
    // plug-in's own window. Deliberately the same shape as learnControlSlotMidi below, because
    // it is the same idea pointed at the other side of the binding — and a user who has met
    // one should not have to learn the other.
    // The dozen you reach for on this synth every time, marked once and remembered per CLASS.
    // Not per part and not per session: it is a fact about the plug-in, not about today's rack.
    if (cmd == "toggleParameterFavourite")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto parameterId = textOf (prop (payload, "parameterId"));
        const auto ceId = targetClassCeId (partId);

        if (ceId.empty() || ! targetParameterExists (partId, parameterId))
        {
            emitError ("Unknown parameter " + parameterId + " on that target.");
            return true;
        }

        loadParameterFavourites();
        auto& ids = parameterFavourites[ceId];
        if (txt::contains (ids, parameterId))
            txt::removeString (ids, parameterId);
        else
            ids.push_back (parameterId);

        emitState();
        if (! saveParameterFavouriteClass (ceId))
            emitError ("Could not save parameter favourites. The existing file was left untouched.");

        // Re-answer with the registry rather than emitting a favourites-only event: the list
        // is rendered from one payload, and a second source for one field is a second thing
        // to keep in step.
        cv::Object again;
        again.set ("cmd", "getParameters");
        again.set ("partId", partId);
        handleCommand (cv::Value (again));
        return true;
    }

    if (cmd == "learnControlSlotParameter")
    {
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto slotId = textOf (prop (payload, "slotId"));
        const auto* page = rack->getPerformance().findPage (pageId);
        if (page == nullptr || page->findSlot (slotId) == nullptr)
        {
            emitError ("Unknown control slot.");
            return true;
        }

        parameterLearnPageId = pageId;
        parameterLearnSlotId = slotId;
        // Armed means the NEXT movement binds. Anything already queued was moved before the
        // click and is not what was meant by it.
        for (auto& [targetId, sync] : partParameters)
        {
            std::set<int> stale;
            std::vector<PartParameterSync::Gesture> staleGestures;
            if (sync.sync != nullptr)
                sync.sync->drain (stale, staleGestures);
        }
        emitParameterLearn (true, pageId, slotId, {});
        return true;
    }

    if (cmd == "cancelLearnControlSlotParameter")
    {
        const auto pageId = std::exchange (parameterLearnPageId, {});
        const auto slotId = std::exchange (parameterLearnSlotId, {});
        emitParameterLearn (false, pageId, slotId, {});
        return true;
    }

    if (cmd == "learnControlSlotMidi")
    {
        const auto pageId = textOf (prop (payload, "pageId"));
        const auto slotId = textOf (prop (payload, "slotId"));
        const auto* page = rack->getPerformance().findPage (pageId);
        if (page == nullptr || page->findSlot (slotId) == nullptr)
        {
            emitError ("Unknown control slot.");
            return true;
        }

        drainControllerEvents();
        midiLearnPageId = pageId;
        midiLearnSlotId = slotId;
        // A pad may arrive before the next drain; arm its input queue immediately.
        refreshSlotNoteListening();
        emitMidiLearn (true, pageId, slotId, -1, 0);
        return true;
    }

    if (cmd == "cancelMidiLearn")
    {
        midiLearnPageId.clear();
        midiLearnSlotId.clear();
        refreshSlotNoteListening();
        emitMidiLearn (false, {}, {}, -1, 0);
        return true;
    }

    if (cmd == "clearControlSlotMidi")
    {
        if (! rack->setSlotMidi (textOf (prop (payload, "pageId")),
                                textOf (prop (payload, "slotId")), -1, 0))
        {
            emitError ("Unknown control slot.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "getHostProject")
    {
        ensureHostProject();
        emitHostProject();
        // Looked at again whenever the Project utility opens: Inno Setup may have been
        // installed since, and the page says whether a build will make an installer.
        const auto hadInstaller = creatorHasInstaller;
        creatorHasInstaller = fileExists (options.installerScript) && fileExists (innoCompiler());
        if (hadInstaller != creatorHasInstaller)
            emitState();
        return true;
    }

    if (cmd == "setHostProject")
    {
        ensureHostProject();

        // Only the authored fields merge; the appId never does. Installer identity is minted
        // once and survives every rename — Inno treats a changed AppId as a different product,
        // which is exactly the upgrade-breaks-into-two-installs bug this rule prevents.
        auto* project = objectOf (hostProject);
        const auto* fields = objectOf (payload);
        if (project != nullptr && fields != nullptr)
        {
            for (const auto* key : { "productName", "version", "publisher" })
                if (fields->contains (key))
                    project->set (key, txt::trim (textOf (prop (payload, key))));
            for (const auto* key : { "includeStandalone", "includeVst3" })
                if (fields->contains (key))
                    project->set (key, boolOf (propOr (payload, key, true)));
            // Its default is the opposite of the two above, so it is read with a false fallback.
            if (fields->contains ("includeStageNotes"))
                project->set ("includeStageNotes",
                                      boolOf (propOr (payload, "includeStageNotes", false)));
        }

        const auto appId = textOf (prop (hostProject, "appId"));
        const auto saved = updateSharedJsonObject (hostProjectFile(), [&] (cv::Object& latest)
        {
            if (! hasProp (latest, "appId") || textOf (prop (latest, "appId")).empty())
                latest.set ("appId", appId);
            if (fields != nullptr)
            {
                for (const auto* key : { "productName", "version", "publisher" })
                    if (fields->contains (key))
                        latest.set (key, txt::trim (textOf (prop (payload, key))));
                for (const auto* key : { "includeStandalone", "includeVst3" })
                    if (fields->contains (key))
                        latest.set (key, boolOf (propOr (payload, key, true)));
                if (fields->contains ("includeStageNotes"))
                    latest.set ("includeStageNotes",
                                        boolOf (propOr (payload, "includeStageNotes", false)));
            }
        });
        if (saved)
            hostProject = fromJson (loadFileAsString (hostProjectFile()));
        else
            emitError ("Could not save the Host Project. The existing manifest was left untouched.");
        emitHostProject();
        return true;
    }

    if (cmd == "buildHostProduct")
    {
        buildHostProduct (payload);
        return true;
    }

    if (cmd == "installCreatorLicence")
    {
        // As installLicence: the text of the file, or (for a scripted driver only,
        // Options::commandsMayNamePaths) a path to it.
        auto text = textOf (prop (payload, "text"));
        if (text.empty())
            if (const auto path = textOf (prop (payload, "path")); ! path.empty())
            {
                if (! options.commandsMayNamePaths)
                {
                    emitError ("Paste the text of the licence instead of naming its file.");
                    emitState();
                    return true;
                }
                text = loadFileAsString (cb::pathFromUtf8 (path));
            }
        if (! options.creator)
            emitError ("Products are built in CONspire, the HoSTage creator; this program has no use for a Creator licence.");
        else if (! creatorLicenceRequired())
            emitError ("This CONspire does not ask for a Creator licence; Build product is open.");
        else if (const auto result = ensureCreatorLicence().install (text); result.failed())
            emitError (result.message);   // a kept licence that does not include this version is in the state, not an error
        emitState();
        return true;
    }

    if (cmd == "removeCreatorLicence")
    {
        if (options.creator && creatorLicenceRequired())
            ensureCreatorLicence().remove();
        emitState();
        return true;
    }

    return false;
}

std::string InstrumentHostService::addEffectSlotFor (const std::string& chainId, const std::string& ceId)
{
    const auto effectId = rack->addEffectSlot (chainId);
    const auto& returns = rack->getPerformance().returns;
    const bool onReturn = std::any_of (returns.begin(), returns.end(), [&] (const auto& chain) { return chain.returnId == chainId; });
    if (const auto mix = builtin::mixWhenInserted (ceId); ! effectId.empty() && ! onReturn && mix < 1.0f)
        rack->setEffectMix (effectId, mix);
    return effectId;
}

bool InstrumentHostService::handleModulationCommands (const std::string& cmd, const cv::Value& payload)
{

    if (cmd == "addEffect")
    {
        const auto chainId = textOf (prop (payload, "chainId"));
        const auto ceId = textOf (prop (payload, "ceId"));

        const auto effectId = addEffectSlotFor (chainId, ceId);
        if (effectId.empty())
        {
            emitError ("Unknown effect chain.");
            return true;
        }

        if (hasProp (payload, "index"))
            rack->moveEffectSlot (effectId, intOf (prop (payload, "index")));
        requestEffect (effectId, ceId, {}, false, "Add insert", true);
        return true;
    }

    if (cmd == "transferChainBlock")
    {
        const auto id = textOf (prop (payload, "id"));
        const auto destination = textOf (prop (payload, "destination"));
        const bool copy = boolOf (prop (payload, "copy"));
        if (textOf (prop (payload, "kind")) == "insert")
        {
            const auto newId = rack->transferEffectSlot (id, destination, copy);
            if (newId.empty()) { emitError ("The insert could not be transferred."); return true; }
            if (copy)
                if (const auto* slot = rack->getPerformance().findEffect (newId); slot && ! slot->pluginCeId.empty())
                {
                    const ScopedValueSetter<bool> restoring (restoringEditHistory, true);
                    requestEffect (newId, slot->pluginCeId);
                    historyRestorationPending = historyPendingLoads > 0;
                }
        }
        else if (textOf (prop (payload, "kind")) == "module")
        {
            const auto source = textOf (prop (payload, "source"));
            const auto* from = rack->getPerformance().findPart (source);
            const auto* to = rack->getPerformance().findPart (destination);
            if (! from || ! to || source == destination || to->midiChain.size() >= 8)
            { emitError ("Choose a different part with space in its MIDI chain."); return true; }
            auto sourceChain = from->midiChain;
            auto targetChain = to->midiChain;
            const auto found = std::find_if (sourceChain.begin(), sourceChain.end(),
                                      [&] (const auto& slot) { return slot.slotId == id; });
            if (found == sourceChain.end()) { emitError ("The MIDI module has left its chain."); return true; }
            auto transferred = *found;
            if (copy) transferred.slotId = cb::uuid();
            targetChain.push_back (transferred);
            if (! copy)
            {
                std::erase_if (sourceChain, [&] (const auto& slot) { return slot.slotId == id; });
                rack->setPartMidiChain (source, std::move (sourceChain));
            }
            rack->setPartMidiChain (destination, std::move (targetChain));
        }
        else { emitError ("Unknown chain block."); return true; }
        savePerformanceModel();
        emitState();
        return true;
    }

    if (cmd == "removeEffect")
    {
        if (! rack->removeEffectSlot (textOf (prop (payload, "effectId"))))
        {
            emitError ("Unknown effect.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "moveEffect")
    {
        if (! rack->moveEffectSlot (textOf (prop (payload, "effectId")),
                                   intOf (propOr (payload, "index", 0))))
        {
            emitError ("Unknown effect.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setInsertLane")
    {
        if (!requireFeature (cl::Feature::advancedRouting)) return true;
        if (!rack->setInsertLane (textOf (prop (payload, "effectId")), boolOf (prop (payload, "laneB"))))
        { emitError ("Choose an insert on a rack part."); return true; }
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setEffectMix")
    {
        if (!rack->setEffectMix (textOf (prop (payload, "effectId")), (float) doubleOf (propOr (payload, "mix", 1.0))))
        { emitError ("Unknown insert or invalid mix."); return true; }
        schedulePerformanceSave();
        emitState();
        return true;
    }
    if (cmd == "setEffectFailSilent")
    {
        if (! rack->setEffectFailSilent (textOf (prop (payload, "effectId")), boolOf (prop (payload, "silent"))))
        { emitError ("Unknown insert."); return true; }
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setEffectBypassed")
    {
        if (! rack->setEffectBypassed (textOf (prop (payload, "effectId")),
                                      boolOf (propOr (payload, "bypassed", false))))
        {
            emitError ("Unknown effect.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "openEffectEditor")
    {
        const auto effectId = textOf (prop (payload, "effectId"));
        if (rack->getEffect (effectId) == nullptr)
        {
            emitError ("That effect is not loaded.");
            return true;
        }

        showEditorForEffect (effectId);
        emitState();
        return true;
    }

    if (cmd == "movePartLayerGroup" || cmd == "addLayerGroup" || cmd == "removeLayerGroup" || cmd == "setLayerGroup"
        || cmd == "addLayerMember" || cmd == "removeLayerMember" || cmd == "setLayerMember")
    {
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto groupId = textOf (prop (payload, "layerGroupId"));
        const auto findGroup = [&performance] (const std::string& id) -> LayerGroup*
        {
            for (auto& group : performance.layerGroups)
                if (group.layerGroupId == id)
                    return &group;
            return nullptr;
        };
        const auto partClaimed = [&performance] (const std::string& partId,
                                                  const std::string& exceptGroupId)
        {
            for (const auto& group : performance.layerGroups)
                if (group.layerGroupId != exceptGroupId)
                    for (const auto& member : group.members)
                        if (member.partId == partId)
                            return true;
            return false;
        };
        const auto canAddPart = [&performance, &partClaimed] (const std::string& partId,
                                                              const std::string& exceptGroupId)
        {
            const auto* part = performance.findPart (partId);
            return part != nullptr && ! part->liveInput && part->midiSourcePartId.empty()
                   && ! partClaimed (partId, exceptGroupId);
        };

        if (cmd == "movePartLayerGroup")
        {
            const auto partId = textOf (prop (payload, "partId"));
            const auto* part = performance.findPart (partId);
            if (!part || part->liveInput || ! part->midiSourcePartId.empty()) return true;
            auto* destination = findGroup (groupId);
            if (! groupId.empty() && !destination) return true;
            int sourceIndex = -1, memberIndex = -1;
            for (int g = 0; g < performance.layerGroups.size(); ++g)
            {
                auto& source = performance.layerGroups[g];
                for (int m = 0; m < source.members.size(); ++m)
                    if (source.members[m].partId == partId)
                    {
                        if (&source == destination) return true;
                        sourceIndex = g;
                        memberIndex = m;
                    }
            }
            if (!destination && sourceIndex < 0) return true;
            if (destination && destination->members.size() >= LayerRouter::maxMembers)
            {
                emitError ("The selected layer group is full.");
                return true;
            }
            if (destination) destination->members.push_back ({ partId, 0.0f, 1.0f, 0.0f });
            if (sourceIndex >= 0)
            {
                auto& members = performance.layerGroups[sourceIndex].members;
                members.erase (members.begin() + memberIndex);
                if (members.size() < 2) performance.layerGroups.erase (performance.layerGroups.begin() + sourceIndex);
            }
        }
        else if (cmd == "addLayerGroup")
        {
            if (performance.layerGroups.size() >= LayerRouter::maxGroups)
            {
                emitError ("The layer-group limit has been reached.");
                return true;
            }

            StringList requested;
            if (const auto* ids = arrayOf (prop (payload, "partIds")))
                for (const auto& id : *ids)
                    if (! txt::contains (requested, textOf (id)))
                        requested.push_back (textOf (id));
            if (requested.empty())
                for (const auto& part : performance.parts)
                    if (canAddPart (part.partId, {}) && requested.size() < 2)
                        requested.push_back (part.partId);

            LayerGroup group;
            group.layerGroupId = cb::uuid();
            group.name = firstCharacters (txt::trim (textOf (propOr (payload,
                "name", "Layer " + std::to_string (performance.layerGroups.size() + 1)))), 80);
            for (const auto& partId : requested)
                if (canAddPart (partId, {}) && group.members.size() < LayerRouter::maxMembers)
                    group.members.push_back ({ partId, 0.0f, 1.0f, 0.0f });

            if (group.members.size() < 2)
            {
                emitError ("A layer group needs two available keyboard parts.");
                return true;
            }
            const auto method=textOf (prop (payload, "method"));
            if (! method.empty())
            {
                if (group.members.size()!=2 || !txt::contains(StringList{"velocity","key","controller","turns"},method))
                { emitError ("Choose two available parts and a layer method."); return true; }
                if(method=="turns") group.allocation="roundRobin";
                else
                {
                    group.source=method=="controller" ? "cc" : method;
                    group.controller=1;
                    group.members[0].maximum=.5f;
                    group.members[1].minimum=.5f;
                    for(auto& member:group.members) member.crossfade=.06f;
                }
            }
            performance.layerGroups.push_back (std::move (group));
        }
        else
        {
            auto* group = findGroup (groupId);
            if (group == nullptr)
            {
                emitError ("Unknown layer group.");
                return true;
            }

            if (cmd == "removeLayerGroup")
            {
                for (auto i = std::ssize (performance.layerGroups); --i >= 0;)
                    if (performance.layerGroups[i].layerGroupId == groupId)
                        performance.layerGroups.erase (performance.layerGroups.begin() + i);
            }
            else if (cmd == "setLayerGroup")
            {
                auto updated = *group;
                const auto* fields = objectOf (payload);
                if (fields != nullptr)
                {
                    if (fields->contains ("name"))
                        updated.name = firstCharacters (txt::trim (textOf (prop (payload, "name"))), 80);
                    if (fields->contains ("enabled"))
                        updated.enabled = boolOf (prop (payload, "enabled"));
                    if (fields->contains ("allocation"))
                    {
                        const auto allocation = textOf (prop (payload, "allocation"));
                        static const StringList valid { "all", "roundRobin", "leastBusy" };
                        if (! txt::contains (valid, allocation))
                        {
                            emitError ("Unknown layer allocation mode.");
                            return true;
                        }
                        updated.allocation = allocation;
                    }
                    if (fields->contains ("source"))
                    {
                        const auto source = textOf (prop (payload, "source"));
                        static const StringList valid {
                            "velocity", "key", "cc", "expression", "macro"
                        };
                        if (! txt::contains (valid, source))
                        {
                            emitError ("Unknown layer source.");
                            return true;
                        }
                        updated.source = source;
                    }
                    if (fields->contains ("controller"))
                        updated.controller = clampTo (0, 127, intOf (prop (payload, "controller")));
                    if (fields->contains ("macroId"))
                        updated.macroId = textOf (prop (payload, "macroId"));
                }
                if (updated.source == "macro"
                    && performance.findMacro (updated.macroId) == nullptr)
                {
                    emitError ("Choose an existing macro for this layer.");
                    return true;
                }
                if (updated.source != "macro")
                    updated.macroId.clear();
                *group = std::move (updated);
            }
            else
            {
                const auto partId = textOf (prop (payload, "partId"));
                if (cmd == "addLayerMember")
                {
                    if (group->members.size() >= LayerRouter::maxMembers)
                    {
                        emitError ("A layer group can contain at most eight parts.");
                        return true;
                    }
                    if (! canAddPart (partId, groupId))
                    {
                        emitError ("That part is unavailable or already belongs to a layer.");
                        return true;
                    }
                    for (const auto& member : group->members)
                        if (member.partId == partId)
                        {
                            emitError ("That part is already in this layer.");
                            return true;
                        }
                    group->members.push_back ({ partId, 0.0f, 1.0f, 0.0f });
                }
                else
                {
                    int memberIndex = -1;
                    for (int i = 0; i < group->members.size(); ++i)
                        if (group->members[i].partId == partId)
                            memberIndex = i;
                    if (memberIndex < 0)
                    {
                        emitError ("That part is not in this layer.");
                        return true;
                    }

                    if (cmd == "removeLayerMember")
                    {
                        group->members.erase (group->members.begin() + memberIndex);
                        if (group->members.size() < 2)
                            for (auto i = std::ssize (performance.layerGroups); --i >= 0;)
                                if (performance.layerGroups[i].layerGroupId == groupId)
                                    performance.layerGroups.erase (performance.layerGroups.begin() + i);
                    }
                    else
                    {
                        auto& member = group->members[memberIndex];
                        const auto source = textOf (prop (payload, "playedSource"));
                        if (source == "velocity" || source == "key")
                        {
                            group->source = source;
                            group->macroId.clear();
                        }
                        const auto* fields = objectOf (payload);
                        if (fields != nullptr && fields->contains ("minimum"))
                            member.minimum = clampTo (
                                0.0f, 1.0f, (float) doubleOf (prop (payload, "minimum")));
                        if (fields != nullptr && fields->contains ("maximum"))
                            member.maximum = clampTo (
                                0.0f, 1.0f, (float) doubleOf (prop (payload, "maximum")));
                        if (member.minimum > member.maximum)
                            std::swap (member.minimum, member.maximum);
                        if (fields != nullptr && fields->contains ("crossfade"))
                            member.crossfade = clampTo (
                                0.0f, 0.5f, (float) doubleOf (prop (payload, "crossfade")));
                    }
                }
            }
        }

        rack->refreshLayerRouting();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "startRangeCapture" || cmd == "nextRangeCapture" || cmd == "finishRangeCapture" || cmd == "cancelRangeCapture")
    {
        handleRangeCapture(cmd,payload);
        return true;
    }
    if (cmd == "startMacroLearn")
    {
        if (!macroLearning)
        {
            macroLearning = true;
            for (const auto& part : rack->getPerformance().parts) rememberMacroStart(part.partId);
            for (const auto& [id, params] : partParameters)
                if (!rack->getPerformance().findPart(id)) rememberMacroStart(id);
        }
        emitState();
        return true;
    }
    if (cmd == "finishMacroLearn" || cmd == "cancelMacroLearn")
    {
        if (macroLearning)
        {
            // A vendor drag and the Done click may arrive within the same UI tick.
            drainParameterEvents();
            finishMacroLearn(cmd == "finishMacroLearn", txt::trim (textOf (prop (payload, "name"))));
        }
        emitState();
        return true;
    }

    if (cmd == "addMacro")
    {
        const auto name = txt::trim (textOf (prop (payload, "name")));
        rack->addMacro (! name.empty() ? name
                                         : "Macro " + std::to_string (rack->getPerformance().macros.size() + 1));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeMacro")
    {
        const auto macroId = textOf (prop (payload, "macroId"));
        if (! rack->removeMacro (macroId))
        {
            emitError ("Unknown macro.");
            return true;
        }
        for (auto& group : const_cast<Performance&> (rack->getPerformance()).layerGroups)
            if (group.source == "macro" && group.macroId == macroId)
            {
                group.source = "velocity";
                group.macroId.clear();
            }
        rack->refreshLayerRouting();
        StringList targets;
        for (const auto& route : rack->getPerformance().modulationRoutes)
            if (route.sourceType == "macro" && route.sourceId == macroId)
            {
                const auto key = route.targetId + "\n" + route.parameterId;
                if (! txt::contains (targets, key))
                    targets.push_back (key);
            }
        for (const auto& key : targets)
            applyModulationTarget (txt::upToFirstOccurrenceOf (key, "\n", false, false),
                                   txt::fromFirstOccurrenceOf (key, "\n", false, false));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "renameMacro")
    {
        auto* macro = rack->findMutableMacro (textOf (prop (payload, "macroId")));
        if (macro == nullptr)
        {
            emitError ("Unknown macro.");
            return true;
        }
        macro->name = txt::trim (textOf (prop (payload, "name")));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setMacroValue")
    {
        auto* macro = rack->findMutableMacro (textOf (prop (payload, "macroId")));
        if (macro == nullptr)
        {
            emitError ("Unknown macro.");
            return true;
        }

        writeTargetBaseValue (macro->macroId, "@macro",
                              clampTo (0.0f, 1.0f,
                                            (float) doubleOf (propOr (payload, "value", 0.0))));
        recordGestureValue (macro->macroId, "@macro", macro->value);

        // Drags stay cheap: targets move now, persistence and the state re-announcement ride
        // the change-end (`final:true`) — or whatever mutation saves next.
        if (boolOf (propOr (payload, "final", false)))
        {
            savePerformance();
            emitState();
        }
        return true;
    }

    if (cmd == "addMacroTarget" || cmd == "removeMacroTarget" || cmd == "setMacroTargetOptions")
    {
        auto* macro = rack->findMutableMacro (textOf (prop (payload, "macroId")));
        if (macro == nullptr)
        {
            emitError ("Unknown macro.");
            return true;
        }

        const auto targetId = textOf (prop (payload, "targetId"));
        const auto parameterId = textOf (prop (payload, "parameterId"));

        if (cmd == "addMacroTarget")
        {
            // A macro driving a macro would be a loop dressed as a feature; page slots may
            // target macros, macros may not.
            if (parameterId == "@macro")
            {
                emitError ("A macro cannot target another macro.");
                return true;
            }
            if (! targetParameterExists (targetId, parameterId))
            {
                emitError ("Unknown parameter " + parameterId + " on that target.");
                return true;
            }

            ControlBinding target;
            target.partId = targetId;
            target.pluginCeId = targetClassCeId (targetId);
            target.parameterId = parameterId;
            bool exists = false;
            for (const auto& t : macro->targets)
                exists = exists || (t.partId == targetId && t.parameterId == parameterId);
            if (! exists)
                macro->targets.push_back (std::move (target));
        }
        else
        {
            for (auto i = std::ssize (macro->targets); --i >= 0;)
            {
                auto& target = macro->targets[i];
                if (target.partId != targetId || target.parameterId != parameterId)
                    continue;

                if (cmd == "removeMacroTarget")
                {
                    macro->targets.erase (macro->targets.begin() + i);
                }
                else
                {
                    const auto* fields = objectOf (payload);
                    if (fields != nullptr)
                    {
                        if (fields->contains ("rangeMin")) target.rangeMin = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "rangeMin")));
                        if (fields->contains ("rangeMax")) target.rangeMax = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "rangeMax")));
                        if (fields->contains ("inverted")) target.inverted = boolOf (prop (payload, "inverted"));
                        if (target.rangeMin > target.rangeMax)
                            std::swap (target.rangeMin, target.rangeMax);
                    }
                }
                break;
            }
        }

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addModulationRoute")
    {
        auto& routes = const_cast<Performance&> (rack->getPerformance()).modulationRoutes;
        if (routes.size() >= 128)
        {
            emitError ("The modulation matrix is full.");
            return true;
        }

        ModulationRoute route;
        route.routeId = cb::uuid();
        route.sourceType = textOf (prop (payload, "sourceType"));
        route.sourceId = (route.sourceType == "macro" || route.sourceType == "lfo"
                          || route.sourceType == "envelope" || route.sourceType == "mseg"
                          || route.sourceType == "random")
                           ? textOf (prop (payload, "sourceId")) : std::string();
        route.sourceChannel = (route.sourceType == "macro" || route.sourceType == "lfo"
                               || route.sourceType == "envelope" || route.sourceType == "mseg"
                               || route.sourceType == "random") ? 0
          : clampTo (0, 16, intOf (propOr (payload, "sourceChannel", 0)));
        route.sourceNumber = (route.sourceType == "macro" || route.sourceType == "lfo"
                              || route.sourceType == "envelope" || route.sourceType == "mseg"
                              || route.sourceType == "random")
          ? 0 : clampTo (0, 127, intOf (propOr (payload, "sourceNumber", 0)));
        route.targetId = textOf (prop (payload, "targetId"));
        route.parameterId = textOf (prop (payload, "parameterId"));
        route.targetCeId = targetClassCeId (route.targetId);
        route.amount = clampTo (-1.0f, 1.0f,
                                     (float) doubleOf (propOr (payload, "amount", 0.25)));

        if (! validModulationSourceType (route.sourceType))
        {
            emitError ("Unknown modulation source.");
            return true;
        }
        if (route.sourceType == "macro" && rack->getPerformance().findMacro (route.sourceId) == nullptr)
        {
            emitError ("Unknown macro source.");
            return true;
        }
        if (route.sourceType == "lfo" && rack->getPerformance().findMidiLfo (route.sourceId) == nullptr)
        {
            emitError ("Unknown LFO source.");
            return true;
        }
        if (route.sourceType == "envelope"
            && rack->getPerformance().findEnvelope (route.sourceId) == nullptr)
        {
            emitError ("Unknown envelope source.");
            return true;
        }
        if (route.sourceType == "mseg" && rack->getPerformance().findMseg (route.sourceId) == nullptr)
        {
            emitError ("Unknown MSEG source.");
            return true;
        }
        if (route.sourceType == "random"
            && rack->getPerformance().findRandomModulator (route.sourceId) == nullptr)
        {
            emitError ("Unknown random modulator source.");
            return true;
        }
        if (route.parameterId == "@macro"
            && route.sourceType != "lfo" && route.sourceType != "envelope"
            && route.sourceType != "mseg" && route.sourceType != "random")
        {
            emitError ("Only a generator can target a macro.");
            return true;
        }
        if (! targetParameterExists (route.targetId, route.parameterId))
        {
            emitError ("Unknown modulation destination.");
            return true;
        }

        bool copiedBase = false;
        for (const auto& existing : routes)
            if (existing.targetId == route.targetId && existing.parameterId == route.parameterId)
            {
                route.baseValue = existing.baseValue;
                copiedBase = true;
                break;
            }
        if (! copiedBase)
        {
            // A destination can exist by name while its plug-in is not loaded: no parameter then.
            auto* destination = isVirtualParameterId (route.parameterId)
                                  ? nullptr : resolveParameter (route.targetId, route.parameterId);
            if (! isVirtualParameterId (route.parameterId) && destination == nullptr)
            {
                emitError ("That modulation destination is not available right now.");
                return true;
            }
            route.baseValue = isVirtualParameterId (route.parameterId)
                                ? virtualParameterValue (route.targetId, route.parameterId)
                                : destination->getValue();
        }

        routes.push_back (route);
        applyModulationTarget (route.targetId, route.parameterId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setModulationRoute")
    {
        auto& routes = const_cast<Performance&> (rack->getPerformance()).modulationRoutes;
        ModulationRoute* route = nullptr;
        const auto routeId = textOf (prop (payload, "routeId"));
        for (auto& candidate : routes)
            if (candidate.routeId == routeId)
            {
                route = &candidate;
                break;
            }
        if (route == nullptr)
        {
            emitError ("Unknown modulation route.");
            return true;
        }

        auto updated = *route;
        const auto* fields = objectOf (payload);
        if (fields != nullptr)
        {
            if (fields->contains ("amount"))
                updated.amount = clampTo (-1.0f, 1.0f, (float) doubleOf (prop (payload, "amount")));
            if (fields->contains ("enabled"))
                updated.enabled = boolOf (prop (payload, "enabled"));
            if (fields->contains ("sourceChannel"))
                updated.sourceChannel = clampTo (0, 16, intOf (prop (payload, "sourceChannel")));
            if (fields->contains ("sourceNumber"))
                updated.sourceNumber = clampTo (0, 127, intOf (prop (payload, "sourceNumber")));
            if (fields->contains ("sourceType"))
            {
                const auto sourceType = textOf (prop (payload, "sourceType"));
                if (! validModulationSourceType (sourceType))
                {
                    emitError ("Unknown modulation source.");
                    return true;
                }
                updated.sourceType = sourceType;
                if (sourceType == "macro" || sourceType == "lfo" || sourceType == "envelope"
                    || sourceType == "mseg" || sourceType == "random")
                    updated.sourceChannel = 0;
                else
                    updated.sourceId.clear();
            }
            if (fields->contains ("sourceId"))
                updated.sourceId = textOf (prop (payload, "sourceId"));
        }
        if (updated.sourceType == "macro"
            && rack->getPerformance().findMacro (updated.sourceId) == nullptr)
        {
            emitError ("Unknown macro source.");
            return true;
        }
        if (updated.sourceType == "lfo"
            && rack->getPerformance().findMidiLfo (updated.sourceId) == nullptr)
        {
            emitError ("Unknown LFO source.");
            return true;
        }
        if (updated.sourceType == "envelope"
            && rack->getPerformance().findEnvelope (updated.sourceId) == nullptr)
        {
            emitError ("Unknown envelope source.");
            return true;
        }
        if (updated.sourceType == "mseg"
            && rack->getPerformance().findMseg (updated.sourceId) == nullptr)
        {
            emitError ("Unknown MSEG source.");
            return true;
        }
        if (updated.sourceType == "random"
            && rack->getPerformance().findRandomModulator (updated.sourceId) == nullptr)
        {
            emitError ("Unknown random modulator source.");
            return true;
        }
        if (updated.parameterId == "@macro"
            && updated.sourceType != "lfo" && updated.sourceType != "envelope"
            && updated.sourceType != "mseg" && updated.sourceType != "random")
        {
            emitError ("Only a generator can target a macro.");
            return true;
        }
        if (updated.sourceType == "macro" || updated.sourceType == "lfo"
            || updated.sourceType == "envelope" || updated.sourceType == "mseg"
            || updated.sourceType == "random")
        {
            updated.sourceChannel = 0;
            updated.sourceNumber = 0;
        }

        *route = updated;
        applyModulationTarget (route->targetId, route->parameterId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeModulationRoute")
    {
        auto& routes = const_cast<Performance&> (rack->getPerformance()).modulationRoutes;
        const auto routeId = textOf (prop (payload, "routeId"));
        ModulationRoute removed;
        bool found = false;
        for (auto i = std::ssize (routes); --i >= 0;)
            if (routes[i].routeId == routeId)
            {
                removed = routes[i];
                routes.erase (routes.begin() + i);
                found = true;
                break;
            }
        if (! found)
        {
            emitError ("Unknown modulation route.");
            return true;
        }

        bool stillTargeted = false;
        for (const auto& route : routes)
            stillTargeted = stillTargeted
                         || (route.targetId == removed.targetId
                             && route.parameterId == removed.parameterId);
        if (stillTargeted)
            applyModulationTarget (removed.targetId, removed.parameterId);
        else if (targetParameterExists (removed.targetId, removed.parameterId)
                 && (isVirtualParameterId (removed.parameterId)
                     || removed.targetCeId == targetClassCeId (removed.targetId)))
            writeTargetValueRaw (removed.targetId, removed.parameterId, removed.baseValue);

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "clearModulationRoutes")
    {
        auto& routes = const_cast<Performance&> (rack->getPerformance()).modulationRoutes;
        const auto removed = routes;
        routes.clear();
        StringList restored;
        for (const auto& route : removed)
        {
            const auto key = route.targetId + "\n" + route.parameterId;
            if (txt::contains (restored, key))
                continue;
            restored.push_back (key);
            if (targetParameterExists (route.targetId, route.parameterId)
                && (isVirtualParameterId (route.parameterId)
                    || route.targetCeId == targetClassCeId (route.targetId)))
                writeTargetValueRaw (route.targetId, route.parameterId, route.baseValue);
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addMidiLfo")
    {
        auto& lfos = const_cast<Performance&> (rack->getPerformance()).midiLfos;
        if (lfos.size() >= 32)
        {
            emitError ("The MIDI LFO rack is full.");
            return true;
        }

        MidiLfo lfo;
        lfo.lfoId = cb::uuid();
        lfo.name = txt::trim (textOf (prop (payload, "name")));
        if (lfo.name.empty())
            lfo.name = "LFO " + std::to_string (lfos.size() + 1);
        lfos.push_back (lfo);
        midiLfoRuntimes.erase (lfo.lfoId);
        tickMidiLfos();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setMidiLfo")
    {
        auto* lfo = const_cast<Performance&> (rack->getPerformance()).findMidiLfo (
            textOf (prop (payload, "lfoId")));
        if (lfo == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return true;
        }

        auto updated = *lfo;
        if (const auto* fields = objectOf (payload); fields != nullptr)
        {
            if (fields->contains ("name"))
            {
                const auto name = txt::trim (textOf (prop (payload, "name")));
                if (! name.empty()) updated.name = name;
            }
            if (fields->contains ("shape"))
            {
                const auto shape = textOf (prop (payload, "shape"));
                if (! validMidiLfoShape (shape))
                {
                    emitError ("Unknown LFO shape.");
                    return true;
                }
                updated.shape = shape;
            }
            if (fields->contains ("enabled"))     updated.enabled = boolOf (prop (payload, "enabled"));
            if (fields->contains ("sync"))        updated.sync = boolOf (prop (payload, "sync"));
            if (fields->contains ("rateHz"))
                updated.rateHz = clampTo (0.01, 40.0, doubleOf (prop (payload, "rateHz")));
            if (fields->contains ("syncBeats"))
                updated.syncBeats = clampTo (0.03125, 64.0, doubleOf (prop (payload, "syncBeats")));
            if (fields->contains ("phaseOffset"))
                updated.phaseOffset = clampTo (0.0f, 1.0f,
                                                     (float) doubleOf (prop (payload, "phaseOffset")));
            if (fields->contains ("minimum"))
                updated.minimum = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "minimum")));
            if (fields->contains ("maximum"))
                updated.maximum = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "maximum")));
        }
        if (updated.minimum > updated.maximum)
            std::swap (updated.minimum, updated.maximum);
        *lfo = updated;
        tickMidiLfos();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "resetMidiLfo")
    {
        const auto lfoId = textOf (prop (payload, "lfoId"));
        if (rack->getPerformance().findMidiLfo (lfoId) == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return true;
        }
        auto& runtime = midiLfoRuntimes[lfoId];
        runtime = {};
        runtime.syncOriginPpq = rack->getEngine().getTransport().getPositionPpq();
        runtime.retriggered = true;
        tickMidiLfos();
        emitState();
        return true;
    }

    if (cmd == "removeMidiLfo")
    {
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto lfoId = textOf (prop (payload, "lfoId"));
        int found = -1;
        for (int i = 0; i < performance.midiLfos.size(); ++i)
            if (performance.midiLfos[i].lfoId == lfoId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown MIDI LFO.");
            return true;
        }

        setModulationSourceValue ("lfo", lfoId, 0, 0, 0.0f);
        for (const auto& output : performance.midiLfos[found].outputs)
        {
            midiLfoLastSentValue.erase (output.outputId);
            midiLfoLastSentSeconds.erase (output.outputId);
        }
        performance.midiLfos.erase (performance.midiLfos.begin() + found);
        midiLfoRuntimes.erase (lfoId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addMidiLfoOutput")
    {
        auto* lfo = const_cast<Performance&> (rack->getPerformance()).findMidiLfo (
            textOf (prop (payload, "lfoId")));
        if (lfo == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return true;
        }
        if (lfo->outputs.size() >= 32)
        {
            emitError ("That LFO has too many MIDI outputs.");
            return true;
        }

        MidiLfoOutput output;
        output.outputId = cb::uuid();
        output.type = textOf (propOr (payload, "type", "cc"));
        output.targetPartId = textOf (prop (payload, "targetPartId"));
        output.channel = clampTo (1, 16, intOf (propOr (payload, "channel", 1)));
        output.number = clampTo (0, output.type == "nrpn" ? 16383 : 127,
                                      intOf (propOr (payload, "number", 1)));
        output.sysexTemplate = txt::trim (textOf (propOr (payload, "sysexTemplate",
                                                                      "F0 7D {value7} F7")));
        if (! validMidiLfoOutputType (output.type))
        {
            emitError ("Unknown MIDI LFO output type.");
            return true;
        }
        const auto* part = rack->getPerformance().findPart (output.targetPartId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("Choose a hardware part for the MIDI LFO output.");
            return true;
        }
        if (output.type == "sysex")
        {
            cm::MidiMessage test;
            if (! buildMidiLfoSysEx (output.sysexTemplate, 0, 0, test))
            {
                emitError ("SysEx must start with F0, end with F7, and contain valid hex bytes or value placeholders.");
                return true;
            }
        }
        // Deliberately stays disabled until the player reviews and enables it.
        lfo->outputs.push_back (output);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setMidiLfoOutput" || cmd == "removeMidiLfoOutput")
    {
        auto* lfo = const_cast<Performance&> (rack->getPerformance()).findMidiLfo (
            textOf (prop (payload, "lfoId")));
        if (lfo == nullptr)
        {
            emitError ("Unknown MIDI LFO.");
            return true;
        }
        const auto outputId = textOf (prop (payload, "outputId"));
        int index = -1;
        for (int i = 0; i < lfo->outputs.size(); ++i)
            if (lfo->outputs[i].outputId == outputId)
            {
                index = i;
                break;
            }
        if (index < 0)
        {
            emitError ("Unknown MIDI LFO output.");
            return true;
        }

        if (cmd == "removeMidiLfoOutput")
        {
            lfo->outputs.erase (lfo->outputs.begin() + index);
            midiLfoLastSentValue.erase (outputId);
            midiLfoLastSentSeconds.erase (outputId);
            savePerformance();
            emitState();
            return true;
        }

        auto updated = lfo->outputs[index];
        if (const auto* fields = objectOf (payload); fields != nullptr)
        {
            if (fields->contains ("type"))          updated.type = textOf (prop (payload, "type"));
            if (fields->contains ("targetPartId"))  updated.targetPartId = textOf (prop (payload, "targetPartId"));
            if (fields->contains ("channel"))
                updated.channel = clampTo (1, 16, intOf (prop (payload, "channel")));
            if (fields->contains ("number"))        updated.number = intOf (prop (payload, "number"));
            if (fields->contains ("sysexTemplate")) updated.sysexTemplate = txt::trim (textOf (prop (payload, "sysexTemplate")));
            if (fields->contains ("enabled"))       updated.enabled = boolOf (prop (payload, "enabled"));
        }
        if (! validMidiLfoOutputType (updated.type))
        {
            emitError ("Unknown MIDI LFO output type.");
            return true;
        }
        updated.number = clampTo (0, updated.type == "nrpn" ? 16383 : 127,
                                       updated.number);
        const auto* target = rack->getPerformance().findPart (updated.targetPartId);
        if (target == nullptr || ! target->hardware)
        {
            emitError ("Choose a hardware part for the MIDI LFO output.");
            return true;
        }
        if (updated.type == "sysex")
        {
            cm::MidiMessage test;
            if (! buildMidiLfoSysEx (updated.sysexTemplate, 0, 0, test))
            {
                emitError ("SysEx must start with F0, end with F7, and contain valid hex bytes or value placeholders.");
                return true;
            }
        }
        lfo->outputs[(std::size_t) index] = updated;
        midiLfoLastSentValue.erase (outputId);
        midiLfoLastSentSeconds.erase (outputId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addEnvelope")
    {
        auto& envelopes = const_cast<Performance&> (rack->getPerformance()).envelopes;
        if (envelopes.size() >= 32)
        {
            emitError ("The envelope rack is full.");
            return true;
        }
        EnvelopeGenerator envelope;
        envelope.envelopeId = cb::uuid();
        envelope.name = txt::trim (textOf (prop (payload, "name")));
        if (envelope.name.empty())
            envelope.name = "Envelope " + std::to_string (envelopes.size() + 1);
        envelopes.push_back (envelope);
        envelopeRuntimes.erase (envelope.envelopeId);
        tickEnvelopeGenerators();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setEnvelope")
    {
        auto* envelope = const_cast<Performance&> (rack->getPerformance()).findEnvelope (
            textOf (prop (payload, "envelopeId")));
        if (envelope == nullptr)
        {
            emitError ("Unknown envelope.");
            return true;
        }
        auto updated = *envelope;
        if (const auto* fields = objectOf (payload); fields != nullptr)
        {
            if (fields->contains ("name"))
            {
                const auto name = txt::trim (textOf (prop (payload, "name")));
                if (! name.empty()) updated.name = name;
            }
            if (fields->contains ("enabled")) updated.enabled = boolOf (prop (payload, "enabled"));
            if (fields->contains ("channel"))
                updated.channel = clampTo (0, 16, intOf (prop (payload, "channel")));
            if (fields->contains ("noteLow"))
                updated.noteLow = clampTo (0, 127, intOf (prop (payload, "noteLow")));
            if (fields->contains ("noteHigh"))
                updated.noteHigh = clampTo (0, 127, intOf (prop (payload, "noteHigh")));
            if (fields->contains ("retrigger")) updated.retrigger = boolOf (prop (payload, "retrigger"));
            if (fields->contains ("attackMs"))
                updated.attackMs = clampTo (0.0, 60000.0, doubleOf (prop (payload, "attackMs")));
            if (fields->contains ("decayMs"))
                updated.decayMs = clampTo (0.0, 60000.0, doubleOf (prop (payload, "decayMs")));
            if (fields->contains ("sustain"))
                updated.sustain = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "sustain")));
            if (fields->contains ("releaseMs"))
                updated.releaseMs = clampTo (0.0, 60000.0, doubleOf (prop (payload, "releaseMs")));
            if (fields->contains ("curve"))
                updated.curve = clampTo (-1.0f, 1.0f, (float) doubleOf (prop (payload, "curve")));
            if (fields->contains ("velocityAmount"))
                updated.velocityAmount = clampTo (0.0f, 1.0f,
                                                        (float) doubleOf (prop (payload, "velocityAmount")));
        }
        if (updated.noteLow > updated.noteHigh)
            std::swap (updated.noteLow, updated.noteHigh);
        const auto filterChanged = updated.channel != envelope->channel
                                || updated.noteLow != envelope->noteLow
                                || updated.noteHigh != envelope->noteHigh;
        *envelope = updated;
        auto& runtime = envelopeRuntimes[envelope->envelopeId];
        if (filterChanged)
        {
            runtime.heldNotes.clear();
            triggerEnvelopeRelease (runtime);
        }
        if (! envelope->enabled)
        {
            runtime = {};
            setModulationSourceValue ("envelope", envelope->envelopeId, 0, 0, 0.0f);
        }
        tickEnvelopeGenerators();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "triggerEnvelope")
    {
        const auto* envelope = rack->getPerformance().findEnvelope (
            textOf (prop (payload, "envelopeId")));
        if (envelope == nullptr)
        {
            emitError ("Unknown envelope.");
            return true;
        }
        auto& runtime = envelopeRuntimes[envelope->envelopeId];
        const auto gate = boolOf (propOr (payload, "gate", true));
        if (gate)
        {
            const auto wasEmpty = runtime.heldNotes.empty();
            runtime.heldNotes.insert (-1); // the editor's audition gate
            if (envelope->enabled && (envelope->retrigger || wasEmpty))
                triggerEnvelopeAttack (*envelope, runtime,
                    clampTo (0.0f, 1.0f,
                                  (float) doubleOf (propOr (payload, "velocity", 1.0))));
        }
        else
        {
            runtime.heldNotes.erase (-1);
            if (runtime.heldNotes.empty())
                triggerEnvelopeRelease (runtime);
        }
        tickEnvelopeGenerators();
        emitState();
        return true;
    }

    if (cmd == "resetEnvelope")
    {
        const auto envelopeId = textOf (prop (payload, "envelopeId"));
        if (rack->getPerformance().findEnvelope (envelopeId) == nullptr)
        {
            emitError ("Unknown envelope.");
            return true;
        }
        envelopeRuntimes[envelopeId] = {};
        setModulationSourceValue ("envelope", envelopeId, 0, 0, 0.0f);
        tickEnvelopeGenerators();
        emitState();
        return true;
    }

    if (cmd == "removeEnvelope")
    {
        auto& envelopes = const_cast<Performance&> (rack->getPerformance()).envelopes;
        const auto envelopeId = textOf (prop (payload, "envelopeId"));
        int found = -1;
        for (int i = 0; i < envelopes.size(); ++i)
            if (envelopes[i].envelopeId == envelopeId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown envelope.");
            return true;
        }
        setModulationSourceValue ("envelope", envelopeId, 0, 0, 0.0f);
        envelopes.erase (envelopes.begin() + found);
        envelopeRuntimes.erase (envelopeId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addMseg")
    {
        auto& msegs = const_cast<Performance&> (rack->getPerformance()).msegs;
        if (msegs.size() >= 32)
        {
            emitError ("The MSEG rack is full.");
            return true;
        }
        MsegGenerator mseg;
        mseg.msegId = cb::uuid();
        mseg.name = txt::trim (textOf (prop (payload, "name")));
        if (mseg.name.empty())
            mseg.name = "MSEG " + std::to_string (msegs.size() + 1);
        const auto addPoint = [&mseg] (float position, float value)
        {
            MsegPoint point;
            point.pointId = cb::uuid();
            point.position = position;
            point.value = value;
            mseg.points.push_back (std::move (point));
        };
        addPoint (0.0f, 0.0f);
        addPoint (0.25f, 1.0f);
        addPoint (0.5f, 0.2f);
        addPoint (0.75f, 0.8f);
        addPoint (1.0f, 0.0f);
        msegs.push_back (std::move (mseg));
        tickMsegs();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setMseg")
    {
        auto* mseg = const_cast<Performance&> (rack->getPerformance()).findMseg (
            textOf (prop (payload, "msegId")));
        if (mseg == nullptr)
        {
            emitError ("Unknown MSEG.");
            return true;
        }
        auto updated = *mseg;
        if (const auto* fields = objectOf (payload); fields != nullptr)
        {
            if (fields->contains ("name"))
            {
                const auto name = txt::trim (textOf (prop (payload, "name")));
                if (! name.empty()) updated.name = name;
            }
            if (fields->contains ("enabled")) updated.enabled = boolOf (prop (payload, "enabled"));
            if (fields->contains ("sync")) updated.sync = boolOf (prop (payload, "sync"));
            if (fields->contains ("rateHz"))
                updated.rateHz = clampTo (0.01, 40.0, doubleOf (prop (payload, "rateHz")));
            if (fields->contains ("syncBeats"))
                updated.syncBeats = clampTo (0.03125, 64.0, doubleOf (prop (payload, "syncBeats")));
            if (fields->contains ("phaseOffset"))
                updated.phaseOffset = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "phaseOffset")));
            if (fields->contains ("points"))
            {
                const auto* pointArray = arrayOf (prop (payload, "points"));
                if (pointArray == nullptr || pointArray->size() < 2 || pointArray->size() > 64)
                {
                    emitError ("An MSEG needs 2 to 64 points.");
                    return true;
                }
                std::vector<MsegPoint> parsed;
                StringList seenIds;
                for (const auto& p : *pointArray)
                {
                    MsegPoint point;
                    point.pointId = textOf (prop (p, "pointId"));
                    if (point.pointId.empty())
                        point.pointId = cb::uuid();
                    if (txt::contains (seenIds, point.pointId))
                    {
                        emitError ("MSEG point identities must be unique.");
                        return true;
                    }
                    seenIds.push_back (point.pointId);
                    point.position = clampTo (0.0f, 1.0f,
                        (float) doubleOf (propOr (p, "position", 0.0)));
                    point.value = clampTo (0.0f, 1.0f,
                        (float) doubleOf (propOr (p, "value", 0.0)));
                    point.curve = clampTo (-1.0f, 1.0f,
                        (float) doubleOf (propOr (p, "curve", 0.0)));
                    parsed.push_back (std::move (point));
                }
                std::sort (parsed.begin(), parsed.end(),
                           [] (const MsegPoint& a, const MsegPoint& b)
                           { return a.position < b.position; });
                parsed[0].position = 0.0f;
                parsed.back().position = 1.0f;
                updated.points = std::move (parsed);
            }
        }
        *mseg = std::move (updated);
        if (! mseg->enabled)
        {
            msegRuntimes[mseg->msegId] = {};
            setModulationSourceValue ("mseg", mseg->msegId, 0, 0, 0.0f);
        }
        tickMsegs();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "resetMseg")
    {
        const auto msegId = textOf (prop (payload, "msegId"));
        if (rack->getPerformance().findMseg (msegId) == nullptr)
        {
            emitError ("Unknown MSEG.");
            return true;
        }
        msegRuntimes[msegId] = {};
        tickMsegs();
        emitState();
        return true;
    }

    if (cmd == "removeMseg")
    {
        auto& msegs = const_cast<Performance&> (rack->getPerformance()).msegs;
        const auto msegId = textOf (prop (payload, "msegId"));
        int found = -1;
        for (int i = 0; i < msegs.size(); ++i)
            if (msegs[i].msegId == msegId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown MSEG.");
            return true;
        }
        setModulationSourceValue ("mseg", msegId, 0, 0, 0.0f);
        msegs.erase (msegs.begin() + found);
        msegRuntimes.erase (msegId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addRandomModulator")
    {
        auto& randoms = const_cast<Performance&> (rack->getPerformance()).randomModulators;
        if (randoms.size() >= 32)
        {
            emitError ("The random modulator rack is full.");
            return true;
        }
        RandomModulator random;
        random.randomId = cb::uuid();
        random.name = txt::trim (textOf (prop (payload, "name")));
        if (random.name.empty())
            random.name = "Random " + std::to_string (randoms.size() + 1);
        const auto requestedMode = textOf (propOr (payload, "mode", "sampleHold"));
        if (validRandomModulatorMode (requestedMode))
            random.mode = requestedMode;
        random.seed = freshRandomSeed();
        randoms.push_back (std::move (random));
        tickRandomModulators();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setRandomModulator")
    {
        auto* random = const_cast<Performance&> (rack->getPerformance()).findRandomModulator (
            textOf (prop (payload, "randomId")));
        if (random == nullptr)
        {
            emitError ("Unknown random modulator.");
            return true;
        }
        auto updated = *random;
        if (const auto* fields = objectOf (payload); fields != nullptr)
        {
            if (fields->contains ("name"))
            {
                const auto name = txt::trim (textOf (prop (payload, "name")));
                if (! name.empty()) updated.name = name;
            }
            if (fields->contains ("mode"))
            {
                const auto mode = textOf (prop (payload, "mode"));
                if (! validRandomModulatorMode (mode))
                {
                    emitError ("Unknown random modulator mode.");
                    return true;
                }
                updated.mode = mode;
            }
            if (fields->contains ("enabled")) updated.enabled = boolOf (prop (payload, "enabled"));
            if (fields->contains ("sync")) updated.sync = boolOf (prop (payload, "sync"));
            if (fields->contains ("rateHz"))
                updated.rateHz = clampTo (0.01, 40.0, doubleOf (prop (payload, "rateHz")));
            if (fields->contains ("syncBeats"))
                updated.syncBeats = clampTo (0.03125, 64.0,
                                                  doubleOf (prop (payload, "syncBeats")));
            if (fields->contains ("seed"))
                updated.seed = clampTo (1, 0x7fffffff, intOf (prop (payload, "seed")));
            if (fields->contains ("probability"))
                updated.probability = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "probability")));
            if (fields->contains ("smoothing"))
                updated.smoothing = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "smoothing")));
            if (fields->contains ("stepSize"))
                updated.stepSize = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "stepSize")));
            if (fields->contains ("chaos"))
                updated.chaos = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "chaos")));
            if (fields->contains ("minimum"))
                updated.minimum = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "minimum")));
            if (fields->contains ("maximum"))
                updated.maximum = clampTo (0.0f, 1.0f,
                    (float) doubleOf (prop (payload, "maximum")));
        }
        if (updated.minimum > updated.maximum)
            std::swap (updated.minimum, updated.maximum);
        *random = std::move (updated);
        randomModulatorRuntimes[random->randomId] = {};
        if (! random->enabled)
            setModulationSourceValue ("random", random->randomId, 0, 0, 0.0f);
        tickRandomModulators();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "resetRandomModulator")
    {
        const auto randomId = textOf (prop (payload, "randomId"));
        if (rack->getPerformance().findRandomModulator (randomId) == nullptr)
        {
            emitError ("Unknown random modulator.");
            return true;
        }
        randomModulatorRuntimes[randomId] = {};
        tickRandomModulators();
        emitState();
        return true;
    }

    if (cmd == "removeRandomModulator")
    {
        auto& randoms = const_cast<Performance&> (rack->getPerformance()).randomModulators;
        const auto randomId = textOf (prop (payload, "randomId"));
        int found = -1;
        for (int i = 0; i < randoms.size(); ++i)
            if (randoms[i].randomId == randomId)
            {
                found = i;
                break;
            }
        if (found < 0)
        {
            emitError ("Unknown random modulator.");
            return true;
        }
        setModulationSourceValue ("random", randomId, 0, 0, 0.0f);
        randoms.erase (randoms.begin() + found);
        randomModulatorRuntimes.erase (randomId);
        savePerformance();
        emitState();
        return true;
    }

    return false;
}

bool InstrumentHostService::handleRoutingCommands (const std::string& cmd, const cv::Value& payload)
{

    if (cmd == "addBus")
    {
        // Buses are routing, and routing is the advanced tier — the same gate the returns
        // and the multi-output pairs already sit behind.
        if (! requireFeature (cl::Feature::advancedRouting))
            return true;

        const auto name = txt::trim (textOf (prop (payload, "name")));
        rack->addBus (! name.empty() ? name
                                       : "Bus " + std::to_string (rack->getPerformance().buses.size() + 1));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeBus")
    {
        if (! rack->removeBus (textOf (prop (payload, "busId"))))
        {
            emitError ("Unknown bus.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "renameBus")
    {
        if (! rack->renameBus (textOf (prop (payload, "busId")),
                              txt::trim (textOf (prop (payload, "name")))))
        {
            emitError ("Unknown bus.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setBusLevel")
    {
        if (! rack->setBusLevel (textOf (prop (payload, "busId")),
                                (float) doubleOf (propOr (payload, "level", 1.0))))
        {
            emitError ("Unknown bus.");
            return true;
        }
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setBusDestination")
    {
        const auto busId = textOf (prop (payload, "busId"));
        const auto destination = textOf (prop (payload, "destinationBusId"));
        if (! rack->setBusDestination (busId, destination))
        {
            // The refusal a person can act on: a loop is the interesting failure here, and
            // saying "unknown bus" for it would send them looking for the wrong thing.
            emitError (rack->getPerformance().findBus (busId) == nullptr
                         ? std::string ("Unknown bus.")
                         : "That would feed a bus back into itself.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setPartDestination")
    {
        if (! rack->setPartDestination (textOf (prop (payload, "partId")),
                                       textOf (prop (payload, "busId"))))
        {
            emitError ("Unknown rack part or bus.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addReturn")
    {
        if (! requireFeature (cl::Feature::advancedRouting))
            return true;

        const auto name = txt::trim (textOf (prop (payload, "name")));
        rack->addReturn (! name.empty() ? name
                                          : "Return " + std::to_string (rack->getPerformance().returns.size() + 1));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeReturn")
    {
        if (! rack->removeReturn (textOf (prop (payload, "returnId"))))
        {
            emitError ("Unknown return.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "renameReturn")
    {
        if (! rack->renameReturn (textOf (prop (payload, "returnId")),
                                 txt::trim (textOf (prop (payload, "name")))))
        {
            emitError ("Unknown return.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setReturnOutput" || cmd == "setPreFaderSend")
    {
        if (! requireFeature (cl::Feature::advancedRouting)) return true;
        const auto id = textOf (prop (payload, "returnId"));
        const bool ok = cmd == "setReturnOutput" ? rack->setReturnOutput (id, intOf (prop (payload, "pair")))
            : rack->setPreFaderSend (textOf (prop (payload, "partId")), id, boolOf (prop (payload, "pre")));
        if (! ok) emitError ("Unknown part, return or output pair.");
        else schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setReturnLevel")
    {
        if (! rack->setReturnLevel (textOf (prop (payload, "returnId")),
                                   (float) doubleOf (propOr (payload, "level", 1.0))))
        {
            emitError ("Unknown return.");
            return true;
        }
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setMonitorPan")
    {
        if (!requireFeature (cl::Feature::advancedRouting)) return true;
        if (!rack->setMonitorPan (textOf (prop (payload, "partId")),textOf (prop (payload, "returnId")),
                                (float) doubleOf (propOr (payload, "pan", 2.0))))
        { emitError ("Choose a part and a monitor mix."); return true; }
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setSendLevel")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto returnId = textOf (prop (payload, "returnId"));
        const auto level = (float) doubleOf (propOr (payload, "level", 0.0));
        if (rack->getPerformance().findPart (partId) == nullptr
            || rack->getPerformance().findReturn (returnId) == nullptr)
        {
            emitError ("Unknown part or return.");
            return true;
        }
        if (boolOf (propOr (payload, "monitorMix", false)))
        {
            if (! requireFeature (cl::Feature::advancedRouting)) return true;
            if (rack->getPerformance().findReturn (returnId)->outputPair <= 0)
            {
                emitError ("Choose a return routed to a monitor output.");
                return true;
            }
            rack->setPreFaderSend (partId, returnId, true);
        }
        writeTargetBaseValue (partId, "@send:" + returnId, level * 0.5f);
        recordGestureValue (partId, "@send:" + returnId, level * 0.5f);
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setExtraOut")
    {
        if (! requireFeature (cl::Feature::advancedRouting))
            return true;

        if (! rack->setExtraOut (textOf (prop (payload, "partId")),
                                intOf (propOr (payload, "pairIndex", 0)),
                                (float) doubleOf (propOr (payload, "gain", 1.0)),payload))
        {
            emitError ("Unknown part, or that is not an extra output pair.");
            return true;
        }
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "removeExtraOut")
    {
        if (! rack->removeExtraOut (textOf (prop (payload, "partId")),
                                   intOf (propOr (payload, "pairIndex", 0))))
        {
            emitError ("That part has no such output route.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setHardwareConfig")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }

        // Absent fields keep their value, like setPartMixer — the command is also how a
        // software part BECOMES hardware, so the current values are the defaults.
        InstrumentRackHost::HardwareConfig config;
        config.midiOutputId       = part->midiOutputId;
        config.midiOutputName     = part->midiOutputName;
        config.midiOutChannel     = part->midiOutChannel;
        config.audioReturnChannel = part->audioReturnChannel;
        config.audioReturnStereo  = part->audioReturnStereo;
        config.programBank        = part->programBank;
        config.programNumber      = part->programNumber;
        config.deviceProfileId    = part->deviceProfileId;

        if (const auto* fields = objectOf (payload))
        {
            if (fields->contains ("midiOutputId"))       config.midiOutputId       = textOf (prop (payload, "midiOutputId"));
            if (fields->contains ("midiOutputName"))     config.midiOutputName     = textOf (prop (payload, "midiOutputName"));
            if (fields->contains ("midiOutChannel"))     config.midiOutChannel     = intOf (prop (payload, "midiOutChannel"));
            if (fields->contains ("audioReturnChannel")) config.audioReturnChannel = intOf (prop (payload, "audioReturnChannel"));
            if (fields->contains ("audioReturnStereo"))  config.audioReturnStereo  = boolOf (prop (payload, "audioReturnStereo"));
            if (fields->contains ("programBank"))        config.programBank        = intOf (prop (payload, "programBank"));
            if (fields->contains ("programNumber"))      config.programNumber      = intOf (prop (payload, "programNumber"));
            if (fields->contains ("deviceProfileId"))    config.deviceProfileId    = textOf (prop (payload, "deviceProfileId"));
        }

        if (part->hardware && ! part->midiConnection.empty() && hasProp (payload, "midiOutputId"))
        {
            auto next=midiConnections;
            next.set(midiInterfaceKey(),part->midiConnection,{config.midiOutputId,config.midiOutputName});
            if (!saveMidiConnections(next)) return true;
        }
        if (! rack->setHardwareConfig (partId, config))
        {
            emitError ("Add an instrument part to configure external MIDI hardware.");
            return true;
        }
        openHardwareMidi (partId);
        restartAudioIfNeeded();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "clearHardware")
    {
        const auto partId = textOf (prop (payload, "partId"));
        if (! rack->clearHardware (partId))
        {
            emitError ("That part is not a hardware instrument.");
            return true;
        }
        resolvedHardwareOutputs.erase (partId);
        hardwareMidiErrors.erase (partId);
        microtuningErrors.erase (partId);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setPartMidiSource")
    {
        // One part driving another: the destination takes the source's chain output instead
        // of the keyboard. Refusals are the model's — a loop, or a part that is not there.
        const auto partId = textOf (prop (payload, "partId"));
        const auto sourcePartId = textOf (prop (payload, "sourcePartId"));
        const auto& performance = rack->getPerformance();
        if (performance.findPart (partId) == nullptr
            || (! sourcePartId.empty() && performance.findPart (sourcePartId) == nullptr))
        {
            emitError ("Unknown rack part.");
            return true;
        }
        if (performance.midiRoutingWouldLoop (partId, sourcePartId))
        {
            emitError (sourcePartId == partId
                         ? "A part cannot take its MIDI from itself."
                         : "That would loop — the source already takes its MIDI from this part.");
            return true;
        }
        if (! rack->setPartMidiSource (partId, sourcePartId))
        {
            emitError ("Remove that part from its layer before giving it another MIDI source.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "sendHardwareProgram")
    {
        if (! rack->sendHardwareProgram (textOf (prop (payload, "partId"))))
        {
            emitError ("That part has no program to send — configure a bank or program first.");
            return true;
        }
        return true;
    }

    // -- hardware total recall -------------------------------------------------------------

    if (cmd == "captureHardwarePatch")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("That part is not a hardware instrument.");
            return true;
        }

        {
            const std::scoped_lock lock (midiActivityLock);
            pendingPatchSysex.clear();
        }
        patchCapture = {};
        patchCapture.armed = true;
        patchCapture.partId = partId;
        patchCaptureListening.store (true);

        // A synth whose handshake knows how to ask for the patch is asked, after the window is
        // open so the first reply cannot arrive before anything is listening. One without is
        // left to its own Send button, as before.
        const auto rules = handshake::resolve (part->hardwareHandshake, part->midiOutputName);
        if (! rules.dumpRequest.empty())
        {
            std::vector<std::uint8_t> request (rules.dumpRequest.begin(), rules.dumpRequest.end());
            const auto messages = splitSysexBlob (request);
            // ported: was a MidiBuffer; the rack sends cr::MidiEvents.
            cr::MidiEvents buffer ((int) messages.size(), totalBytes (messages));
            for (const auto& message : messages)
                buffer.add (0, message.getRawData(), message.getRawDataSize());
            patchCapture.requested = rack->sendHardwareMidi (partId, buffer);
        }
        emitHardwarePatchCapture (true, partId, 0, 0);
        return true;
    }

    if (cmd == "cancelHardwarePatchCapture")
    {
        patchCaptureListening.store (false);
        {
            const std::scoped_lock lock (midiActivityLock);
            pendingPatchSysex.clear();
        }
        patchCapture = {};
        emitHardwarePatchCapture (false, {}, 0, 0);
        return true;
    }

    if (cmd == "finishHardwarePatchCapture")
    {
        // Whatever arrived in the window is the patch, so drain first: the last message may
        // still be sitting in the observer's queue when the player presses Done.
        drainHardwarePatchCapture();

        if (! patchCapture.armed)
        {
            emitError ("No patch capture is running.");
            return true;
        }

        const auto partId = patchCapture.partId;
        auto messages = std::move (patchCapture.messages);
        patchCaptureListening.store (false);
        patchCapture = {};

        if (messages.empty())
        {
            emitHardwarePatchCapture (false, {}, 0, 0);
            emitError ("Nothing arrived. Send a patch dump from the synth while capture is armed.");
            return true;
        }

        std::vector<std::uint8_t> blob;
        for (const auto& message : messages)
            blob.insert (blob.end(), message.getRawData(), message.getRawData() + message.getRawDataSize());

        auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitHardwarePatchCapture (false, {}, 0, 0);
            emitError ("Unknown rack part.");
            return true;
        }

        auto name = txt::trim (textOf (prop (payload, "name")));
        if (name.empty())
            name = "Captured patch";

        if (! rack->setHardwarePatch (partId, cb::toBase64 ({ (const char*) blob.data(), blob.size() }), name))
        {
            emitHardwarePatchCapture (false, {}, 0, 0);
            emitError ("Unknown rack part.");
            return true;
        }

        emitHardwarePatchCapture (false, partId, (int) messages.size(), (int) blob.size());
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "clearHardwarePatch")
    {
        const auto partId = textOf (prop (payload, "partId"));
        if (! rack->setHardwarePatch (partId, {}, {}))
        {
            emitError ("Unknown rack part.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setHardwareRestorePolicy")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto policy = textOf (prop (payload, "policy"));
        if (policy != "ask" && policy != "always" && policy != "never")
        {
            emitError ("Restore policy must be ask, always or never.");
            return true;
        }
        if (! rack->setHardwareRestorePolicy (partId, policy))
        {
            emitError ("Unknown rack part.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setHardwareHandshake")
    {
        // How the synth answers what it is sent: "auto", "none", a preset's id, or "custom"
        // with its own patterns. A custom pattern that does not parse is refused here, by name,
        // rather than stored and quietly ignored at send time.
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("That part is not a hardware instrument.");
            return true;
        }

        auto setting = handshake::Setting::fromVar (payload);
        if (! setting.isAuto() && setting.mode != "none" && setting.mode != "custom"
            && handshake::findPreset (setting.mode) == nullptr)
        {
            emitError ("Unknown handshake: " + setting.mode + ".");
            return true;
        }
        if (setting.mode == "custom")
        {
            std::vector<handshake::Pattern> compiled;
            std::string error;
            if (! handshake::compile (setting.ack, compiled, error)
                || ! handshake::compile (setting.refuse, compiled, error)
                || ! handshake::compile (setting.wait, compiled, error))
            {
                emitError ("That handshake pattern does not parse. " + error);
                return true;
            }
            std::vector<std::uint8_t> request;
            if (! setting.dumpRequest.empty() && ! handshake::parseMessages (setting.dumpRequest, request, error))
            {
                emitError ("The patch request is not a message HoSTage can send. " + error);
                return true;
            }
        }
        else
        {
            const auto mode = setting.mode;
            setting = {};
            setting.mode = mode;
        }

        rack->setHardwareHandshake (partId, setting);
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "compareHardwarePatches")
    {
        // What changed between the patch on a part and one in the library — or between two
        // library patches. Offsets, not meanings: the bytes stay unread here as everywhere.
        ensureLibrary();
        const auto partId = textOf (prop (payload, "partId"));
        const auto recordIdA = textOf (prop (payload, "recordIdA"));
        const auto recordId = textOf (propOr (payload, "recordId", prop (payload, "recordIdB")));

        std::string nameA, nameB, blobA, blobB;
        if (! partId.empty())
        {
            const auto* part = rack->getPerformance().findPart (partId);
            if (part == nullptr || ! part->hardware)
            {
                emitError ("That part is not a hardware instrument.");
                return true;
            }
            if (part->hardwarePatchBase64.empty())
            {
                emitError ("That part has no captured patch to compare.");
                return true;
            }
            nameA = ! part->hardwarePatchName.empty() ? part->hardwarePatchName
                                                         : std::string ("The part's patch");
            blobA = part->hardwarePatchBase64;
        }
        else if (const auto* a = library->find (recordIdA); a != nullptr && a->sourceType == "hardwarePatch")
        {
            nameA = a->name;
            blobA = a->stateBlobBase64;
        }
        else
        {
            emitError ("Name a hardware part or a hardware patch record to compare from.");
            return true;
        }

        const auto* b = library->find (recordId);
        if (b == nullptr || b->sourceType != "hardwarePatch")
        {
            emitError ("That library record is not a hardware patch.");
            return true;
        }
        nameB = b->name;
        blobB = b->stateBlobBase64;

        // ported: standard base64 now (cb::fromBase64), as the patch is written.
        const auto decodedA = cb::fromBase64 (blobA), decodedB = cb::fromBase64 (blobB);
        if (! decodedA || ! decodedB)
        {
            emitError ("One of the patches could not be read back.");
            return true;
        }
        const std::vector<std::uint8_t> bytesA (decodedA->begin(), decodedA->end()), bytesB (decodedB->begin(), decodedB->end());

        auto result = patchDiff::toVar (patchDiff::compare (bytesA, bytesB));
        if (auto* obj = objectOf (result))
        {
            obj->set ("partId",   partId);
            obj->set ("recordId", recordId);
            obj->set ("nameA",    nameA);
            obj->set ("nameB",    nameB);
        }
        if (options.emit != nullptr)
            options.emit ("instrumentHostPatchCompare", result);
        return true;
    }

    if (cmd == "sendHardwarePatch")
    {
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr || ! part->hardware)
        {
            emitError ("That part is not a hardware instrument.");
            return true;
        }
        if (part->hardwarePatchBase64.empty())
        {
            emitError ("That part has no captured patch to send.");
            return true;
        }

        const auto before = patchSends.size();
        queueHardwarePatchSend (partId);
        if (patchSends.size() == before && before == 0)
        {
            emitError ("That part's captured patch could not be read back.");
            return true;
        }
        return true;
    }

    return false;
}

} // namespace conspire::host
