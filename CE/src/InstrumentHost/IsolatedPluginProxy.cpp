#include "HostedParameterGroups.h"
#include "IsolatedPluginProxy.h"
#include "EditorSnapshot.h"
#include "LiveWorkerDiagnostics.h"
#include "PluginWorkerJob.h"
#include <juce_cryptography/juce_cryptography.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <thread>
#if JUCE_MAC
 #include <unistd.h>
 #define HOSTAGE_MAC_REMOTE_HOST 1
 #include "MacRemoteEditor.h"
#endif

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif JUCE_LINUX
 #include <juce_gui_extra/juce_gui_extra.h>
 #include <unistd.h>
 #include <X11/extensions/shape.h>
#endif

namespace conspire::host
{
using namespace plugin_worker;

namespace
{
juce::uint32 currentProcessId() noexcept
{
#if JUCE_WINDOWS
    return static_cast<juce::uint32> (GetCurrentProcessId());
#elif JUCE_LINUX || JUCE_MAC
    return static_cast<juce::uint32> (::getpid());
#else
    return 0;
#endif
}

juce::MemoryBlock jsonPayload (const juce::var& value)
{
    const auto json = juce::JSON::toString (value, true);
    juce::MemoryBlock result;
    result.append (json.toRawUTF8(), static_cast<size_t> (json.getNumBytesAsUTF8()));
    return result;
}
} // namespace

struct IsolatedPluginProxy::Connection
{
    ~Connection()
    {
        if (process != nullptr && process->isRunning())
        {
            LiveWorkerDiagnostics::append (diagnosticLog, "worker_forced_stop", generation,
                                           pluginName, "proxy connection was destroyed");
            process->kill();
        }
    }

    juce::uint32 generation = 0;
    SharedMemoryNames names;
    std::unique_ptr<SharedDataPlaneMapping> mapping;
    std::unique_ptr<PluginWorkerControlChannel> control;
    std::unique_ptr<PluginWorkerJob> job;
    std::unique_ptr<juce::ChildProcess> process;
    juce::File diagnosticLog;
    juce::String pluginName;
};

class IsolatedPluginProxy::RemoteParameter final : public juce::HostedAudioProcessorParameter, public HostedParameterGroup
{
public:
    RemoteParameter (IsolatedPluginProxy& ownerToUse, ParameterMetadata metadataToUse)
        : juce::HostedAudioProcessorParameter (1), owner (ownerToUse),
          metadata (std::move (metadataToUse)),
          value (std::make_shared<std::atomic<float>>(metadata.value))
    {
    }

    std::shared_ptr<std::atomic<float>> mirror()const{return value;}
    float getValue() const override { return value->load (std::memory_order_acquire); }
    void setValue (float newValue) override
    {
        const auto normal = juce::jlimit (0.0f, 1.0f, newValue);
        value->store (normal, std::memory_order_release);
        // Keep the host command separate from the display mirror, which worker feedback
        // updates too. Both delivery paths must see the same value for a given revision.
        auto previous = hostEdit.load();
        juce::uint64 next;
        do {
            next = ((previous + (juce::uint64 { 1 } << 32)) & 0xffffffff00000000ULL)
                 | std::bit_cast<juce::uint32> (normal);
        } while (! hostEdit.compare_exchange_weak (previous, next));
    }
    float getDefaultValue() const override { return metadata.defaultValue; }
    juce::String getName (int maximumLength) const override
    {
        return metadata.name.substring (0, maximumLength);
    }
    juce::String getLabel() const override { return metadata.label; }
    juce::String groupPath() const override { return metadata.group; }
    juce::String getText (float normalisedValue, int maximumLength) const override
    {
        return owner.parameterText (metadata.index, normalisedValue, maximumLength);
    }
    int getNumSteps() const override { return metadata.steps; }
    bool isDiscrete() const override { return metadata.discrete; }
    bool isBoolean() const override { return metadata.discrete && metadata.steps == 2; }
    bool isAutomatable() const override { return metadata.automatable; }
    float getValueForText (const juce::String& text) const override
    {
        return owner.parameterValueFromText (metadata.index, text);
    }
    juce::String getParameterID() const override { return metadata.id; }

    ParameterEvent hostCommand() const noexcept
    {
        const auto edit = hostEdit.load();
        return { static_cast<juce::uint32> (metadata.index), 0,
                 std::bit_cast<float> (static_cast<juce::uint32> (edit)), parameterValue,
                 static_cast<juce::uint32> (edit >> 32) };
    }
    juce::uint32 flushedRevision = 0; // serialized by requestLock
    void setFromWorker (float newValue)
    {
        const auto normal = juce::jlimit (0.0f, 1.0f, newValue);
        if (normal != value->exchange (normal, std::memory_order_acq_rel))
            sendValueChangedMessageToListeners (normal);
    }

private:
    IsolatedPluginProxy& owner;
    const ParameterMetadata metadata;
    std::shared_ptr<std::atomic<float>> value;
    std::atomic<juce::uint64> hostEdit { 0 };
};

// The vendor editor, inside Hostage's window, drawn by another process.
//
// This component is what the pane and the floating windows are handed for an isolated
// plug-in, and on screen it is COVERED by the plug-in's real interface: the worker creates
// its editor window as a child of whichever Hostage window this component is showing in,
// and this component keeps that child exactly over itself. A child window cannot be behind
// its parent, has no taskbar button, and needs nobody to win the foreground — which is the
// whole of what two earlier versions of this class were trying to arrange with a placeholder
// and a separate top-level window, and could not. This is how WebView2 sits in the same
// window, and how JUCE itself hosts an in-process VST3's view.
//
// The child is created when this component first has a peer to be a child of, not in the
// constructor, because the editor is built before it is placed. Its size is the worker's to
// decide: a vendor GUI that resizes itself changes the child, and a poll asks for the new
// size and resizes this component to match, which the pane and the floating window already
// follow. Position is Hostage's: the same arithmetic juce::HWNDComponent uses, without
// HWNDComponent itself, whose destructor destroys the window it hosts and reparents it to
// the desktop first — right for a window this process created, wrong for one it borrowed.
class IsolatedPluginProxy::RemoteEditor final : public juce::AudioProcessorEditor,
                                                 public editorSnapshot::ForeignWindowSource,
                                                private juce::Timer
{
public:
    explicit RemoteEditor (IsolatedPluginProxy& ownerToUse)
        : juce::AudioProcessorEditor (&ownerToUse), owner (ownerToUse)
    {
        setOpaque (true);
       #if JUCE_MAC
        nativeView = [[HostageRemoteEditorView alloc] initWithFrame:NSMakeRect (0, 0, 420, 240)];
        nativeView.wantsLayer = YES;
        nativeView.layer.masksToBounds = YES;
        nativeView->forward = [this] (const juce::var& event)
        {
            juce::MemoryBlock reply;
            juce::String error;
            owner.request (MessageType::editorInput, jsonPayload (event), MessageType::editorInput,
                           reply, 100, error, false);
        };
        macView.setView (nativeView);
        [nativeView release]; // NSViewComponent owns the view from now on.
        addAndMakeVisible (macView);
       #endif
       #if JUCE_LINUX
        addAndMakeVisible (socket);
       #endif
        setSize (420, 240);     // until the worker says what the editor measures
        watcher = std::make_unique<Watcher> (*this);
    }

    ~RemoteEditor() override
    {
       #if JUCE_MAC
        nativeView->forward = {};
        macView.setView (nullptr);
        nativeView = nil;
       #endif
        stopTimer();
        watcher.reset();
        // Close also cancels/parks an editor that is still opening and has not published its
        // child handle yet. Otherwise the worker can finish into a parent that has just died.
        if (hostWindow != 0)
            closeWorkerEditor();
    }

    // The worker's window, for the thumbnail capture: the pixels are there, not in this.
    juce::int64 foreignWindowHandle() const override
    {
       #if JUCE_MAC
        return 0; // A remote NSView pointer is not a cross-process window identifier.
       #else
        return child;
       #endif
    }

    juce::Image foreignWindowSnapshot() override
    {
       #if JUCE_MAC
        if (child == 0) return {};
        juce::MemoryBlock png;
        juce::String error;
        if (owner.request (MessageType::editorSnapshot, {}, MessageType::editorSnapshot,
                           png, 1500, error, false) && png.getSize() > 0)
            return juce::ImageFileFormat::loadFrom (png.getData(), png.getSize());
       #endif
        return {};
    }

    void paint (juce::Graphics& graphics) override
    {
        graphics.fillAll (juce::Colour (0xff171a1d));
        if (child != 0)
            return;         // the plug-in's own window is over this
        graphics.setColour (juce::Colour (0xff9aa5b1));
        graphics.setFont (14.0f);
        graphics.drawFittedText (failure.isNotEmpty() ? failure
                                                       : "Opening " + owner.getName() + "…",
                                 getLocalBounds().reduced (18), juce::Justification::centred, 3);
    }

private:
    // Movement, visibility and peer changes of this component and every ancestor — a
    // scrolled pane, a dragged window — all reach here. Kept as a separate object rather
    // than a second base class so nothing observes this component before it is whole.
    class Watcher final : public juce::ComponentMovementWatcher
    {
    public:
        explicit Watcher (RemoteEditor& editorToWatch)
            : juce::ComponentMovementWatcher (&editorToWatch), editor (editorToWatch) {}
        void componentMovedOrResized (bool, bool) override { editor.place(); }
        void componentPeerChanged() override { editor.peerChanged(); }
        void componentVisibilityChanged() override { editor.place(); }
    private:
        RemoteEditor& editor;
    };

   #if JUCE_LINUX
    juce::XEmbedComponent socket;
    std::unique_ptr<Display, decltype (&XCloseDisplay)> shapeDisplay { XOpenDisplay (nullptr), XCloseDisplay };

    void resized() override { socket.setBounds (getLocalBounds()); }
   #endif

    juce::int64 currentPeerHandle()
    {
       #if JUCE_LINUX
        return getPeer() != nullptr ? static_cast<juce::int64> (socket.getHostWindowID()) : 0;
       #else
        if (auto* peer = getPeer())
            return static_cast<juce::int64> (
                reinterpret_cast<juce::pointer_sized_int> (peer->getNativeHandle()));
        return 0;
       #endif
    }

    void closeWorkerEditor()
    {
       #if JUCE_LINUX
        // Detach while the worker still owns a live X11 window.
        socket.removeClient();
       #endif
        owner.sendEditorClose();
    }

    // A new peer means a new parent for the child. Close asks the worker to park the native
    // window before the old parent disappears; open reparents that same window to this peer.
    void peerChanged()
    {
        const auto handle = currentPeerHandle();
        if (handle == hostWindow)
        {
            place();
            return;
        }
        if (hostWindow != 0)
        {
            stopTimer();
            closeWorkerEditor();
            child = 0;
           #if JUCE_MAC
            nativeView.layer.sublayers = @[];
           #endif
            childPixelSize = {};
        }
        hostWindow = handle;
        if (hostWindow == 0)
        {
            repaint();
            return;
        }

        openRequestedMs = juce::Time::getMillisecondCounterHiRes();
        readyReported = false;
        if (owner.sendEditorOpen (hostWindow))
        {
            failure.clear();
            startTimer (20);        // until it is there; slower once it is
        }
        else
        {
            failure = owner.getName() + " did not open its interface.";
        }
        repaint();
    }

    // The worker builds the editor in the background and this asks how it is going. Before
    // it is there: 50 times a second, so a prewarmed editor appears in about one frame.
    // After: 4 times a second, to follow a vendor GUI that resizes itself. Each ask
    // returns in well under a millisecond — the worker answers from what its message thread
    // last published, without waiting for that thread — so the host is never parked on the
    // pipe while a plug-in spends seconds drawing its skin.
    void timerCallback() override
    {
        juce::String state;
        juce::int64 nativeHandle = 0;
        int width = 0, height = 0, stallMs = 0, workerOpenMs = 0, prewarmMs = 0;
        bool reused = false, prewarmed = false;
        if (! owner.sendEditorStatus (state, nativeHandle, width, height, stallMs,
                                      workerOpenMs, reused, prewarmMs, prewarmed))
            return;             // a control failure is the guard's business, not this timer's
        if (prewarmed && ! prewarmReported)
        {
            prewarmReported = true;
            owner.logDiagnostic ("editor_prewarmed",
                                 "constructed by worker in " + juce::String (prewarmMs)
                                     + " ms before it was requested");
        }
        // The worker measures the longest single turn of its message loop. Logged when it
        // is long and getting longer, so a plug-in whose window hogs that thread is named
        // in the same log as everything else, rather than inferred from "busy" replies.
        if (stallMs >= 250 && stallMs > reportedStallMs)
        {
            reportedStallMs = stallMs;
            owner.logDiagnostic ("worker_message_thread_stall",
                                 "longest dispatch " + juce::String (stallMs)
                                     + " ms while constructing or showing the editor");
        }

        if (state == "ready" && nativeHandle != 0)
        {
            // A handle can be reused after the worker parked/reparented it, or replaced if a
            // vendor invalidated its window. Either way, forget the old placement geometry.
            if (child != nativeHandle)
            {
                child = nativeHandle;
                childPixelSize = {};
                placedArea = {};
                placedClipArea = {};
                placedShowing = false;
               #if JUCE_MAC
                if (macEditor::supported())
                {
                    CALayer* remote = [NSClassFromString (@"CALayerHost") layer];
                    [(id) remote setContextId:(unsigned) child];
                    remote.frame = nativeView.bounds;
                    remote.autoresizingMask = 0;
                    nativeView.layer.sublayers = @[remote];
                }
               #endif
                startTimer (250);
                repaint();
            }

            // A VST3 reports its editor extent in native pixels. The worker wraps that editor
            // in a DPI-aware JUCE peer, which makes the OUTER HWND 125% larger on a 125% display.
            // The protocol's reported size is still the plug-in content size and is therefore
            // the size the borrowed HWND must keep. Hostage converts it to logical units once.
            updateSizeFromChild (width, height);
            if (! readyReported)
            {
                readyReported = true;
                const auto elapsed = juce::jmax (
                    0, static_cast<int> (std::round (
                        juce::Time::getMillisecondCounterHiRes() - openRequestedMs)));
                owner.logDiagnostic ("editor_ready",
                                     "visible after " + juce::String (elapsed) + " ms; "
                                         + (reused ? "reparented" : "constructed") + " by worker in "
                                         + juce::String (workerOpenMs) + " ms; "
                                         + juce::String (width) + "x" + juce::String (height)
                                         + " content pixels, " + juce::String (measuredWindowPixelSize.x)
                                         + "x" + juce::String (measuredWindowPixelSize.y)
                                         + " wrapper pixels before correction, "
                                         + juce::String (getWidth()) + "x" + juce::String (getHeight())
                                         + " host units");
            }
            place();
        }
        else if (state == "opening" || state == "idle")
        {
            // Being rebuilt (or a close still in flight ahead of the open): the old window,
            // if any, is no longer ours to place. Keep asking.
            if (child != 0)
            {
                child = 0;
               #if JUCE_MAC
                nativeView.layer.sublayers = @[];
               #endif
                childPixelSize = {};
                startTimer (20);
                repaint();
            }
           #if JUCE_MAC
            failure = state == "idle" ? "Plug-in editor closed. Double-click here to reopen." : juce::String();
            startTimer (state == "idle" ? 250 : 20);
            repaint();
           #endif
        }
        else if (state == "failed")
        {
            stopTimer();
            child = 0;
           #if JUCE_MAC
            nativeView.layer.sublayers = @[];
           #endif
            failure = owner.getName() + " did not open its interface.";
            repaint();
        }
    }

   #if JUCE_MAC
    void resized() override { place(); }
    juce::NSViewComponent macView;
    HostageRemoteEditorView* nativeView = nil;
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (hostWindow != 0) owner.sendEditorOpen (hostWindow);
    }
   #endif

    void updateSizeFromChild (int reportedWidth, int reportedHeight)
    {
        auto logicalWidth = reportedWidth;
        auto logicalHeight = reportedHeight;

       #if JUCE_WINDOWS
        measuredWindowPixelSize = {};
        if (child != 0)
        {
            RECT client {};
            const auto hwnd = reinterpret_cast<HWND> (
                static_cast<juce::pointer_sized_int> (child));
            if (::GetClientRect (hwnd, &client) != FALSE)
            {
                const auto measured = juce::Point<int> {
                    juce::jmax (0, static_cast<int> (client.right - client.left)),
                    juce::jmax (0, static_cast<int> (client.bottom - client.top)) };
                if (measured.x > 0 && measured.y > 0)
                    measuredWindowPixelSize = measured;
            }
        }

        // The worker's Frame is sized directly from AudioProcessorEditor::getWidth/Height,
        // before its desktop peer scales the wrapper. That makes the reported dimensions the
        // authoritative native content extent. The HWND measurement is only a fallback for an
        // older/malformed worker that did not publish a usable size.
        if (reportedWidth > 0 && reportedHeight > 0)
            childPixelSize = { reportedWidth, reportedHeight };
        else if (measuredWindowPixelSize.x > 0 && measuredWindowPixelSize.y > 0)
            childPixelSize = measuredWindowPixelSize;

        if (childPixelSize.x > 0 && childPixelSize.y > 0)
        {
            const auto* peer = getPeer();
            const auto scale = peer != nullptr
                                   ? juce::jmax (0.01, peer->getPlatformScaleFactor())
                                   : 1.0;
            logicalWidth = juce::jmax (1, juce::roundToInt (
                static_cast<double> (childPixelSize.x) / scale));
            logicalHeight = juce::jmax (1, juce::roundToInt (
                static_cast<double> (childPixelSize.y) / scale));
        }
       #endif

        if (logicalWidth > 0 && logicalHeight > 0
            && (logicalWidth != getWidth() || logicalHeight != getHeight()))
            setSize (logicalWidth, logicalHeight);
    }

    // The child over this component, in the peer's physical pixels: the peer's own account
    // of where this component is, scaled as juce::HWNDComponent scales it. Its size remains
    // the worker-reported VST3 content extent rather than the DPI-enlarged outer wrapper.
    // The native child must respect the vertical card boundaries and the right edge of each
    // JUCE viewport, or it paints above adjacent editors and their scrollbars. Its left edge
    // deliberately remains unclipped: scrolling a wide editor right may let it slide out over
    // the workspace, which is the useful pane behaviour rather than squeezing the plug-in.
    void place()
    {
       #if JUCE_MAC
        if (nativeView == nil) return;
        // NSViewComponent bypasses JUCE ancestor clipping. Keep the top, bottom
        // and right edges inside each viewport, protecting headers and both bars.
        // The left edge intentionally flies out over the workspace when panning;
        // only the host peer clips that edge, matching Windows and Linux.
        auto* peer = getPeer();
        auto clip = getLocalBounds();
        for (auto* ancestor = getParentComponent(); ancestor != nullptr;
             ancestor = ancestor->getParentComponent())
        {
            const auto bounds = getLocalArea (ancestor, ancestor->getLocalBounds());
            const auto left = peer != nullptr && ancestor == &peer->getComponent()
                                ? bounds.getX() : juce::jmin (0, bounds.getX());
            clip = clip.getIntersection (bounds.withLeft (left));
        }
        macView.setBounds (clip);
        nativeView->contentOffset = NSMakePoint (clip.getX(), clip.getY());
        macView.setVisible (isShowing() && ! clip.isEmpty());
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        for (CALayer* remote in nativeView.layer.sublayers)
            remote.frame = CGRectMake (-clip.getX(), -clip.getY(), getWidth(), getHeight());
        [CATransaction commit];
       #elif JUCE_LINUX
        auto* peer = getPeer();
        if (child == 0 || peer == nullptr)
            return;

        // XEmbed observes the socket itself. A JUCE viewport scroll or dock resize
        // moves its ancestors without changing the socket's local bounds.
        const auto area = peer->getAreaCoveredBy (*this);
        auto clip = getLocalBounds();
        for (auto* parent = getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        {
            const auto bounds = getLocalArea (parent, parent->getLocalBounds());
            // The right-hand dock pans a wide editor out over the rack, just as
            // on Windows. The peer itself is still the outermost left edge.
            const auto left = parent == &peer->getComponent() ? bounds.getX()
                                                              : juce::jmin (0, bounds.getX());
            clip = clip.getIntersection (bounds.withLeft (left));
        }

        const auto scale = peer->getPlatformScaleFactor() * peer->getComponent().getDesktopScaleFactor();
        const auto pixelClip = (clip * scale);
        const auto showing = isShowing() && ! pixelClip.isEmpty();
        if (area == placedArea && pixelClip == placedClipArea && showing == placedShowing)
            return;

        socket.updateEmbeddedBounds();
        if (shapeDisplay != nullptr)
        {
            XRectangle rect { static_cast<short> (pixelClip.getX()), static_cast<short> (pixelClip.getY()),
                              static_cast<unsigned short> (pixelClip.getWidth()),
                              static_cast<unsigned short> (pixelClip.getHeight()) };
            XShapeCombineRectangles (shapeDisplay.get(), socket.getHostWindowID(), ShapeBounding,
                                     0, 0, &rect, showing ? 1 : 0, ShapeSet, Unsorted);
            XFlush (shapeDisplay.get());
        }
        placedArea = area;
        placedClipArea = pixelClip;
        placedShowing = showing;
       #elif JUCE_WINDOWS
        if (child == 0)
            return;
        auto* peer = getPeer();
        if (peer == nullptr)
            return;
        auto area = (peer->getAreaCoveredBy (*this).toFloat()
                     * peer->getPlatformScaleFactor()).getSmallestIntegerContainer();
        if (childPixelSize.x > 0 && childPixelSize.y > 0)
            area.setSize (childPixelSize.x, childPixelSize.y);

        auto visibleTop = area.getY();
        auto visibleRight = area.getRight();
        auto visibleBottom = area.getBottom();
        for (auto* ancestor = getParentComponent(); ancestor != nullptr;
             ancestor = ancestor->getParentComponent())
        {
            const auto ancestorArea = (peer->getAreaCoveredBy (*ancestor).toFloat()
                                       * peer->getPlatformScaleFactor()).getSmallestIntegerContainer();
            visibleTop = juce::jmax (visibleTop, ancestorArea.getY());
            visibleRight = juce::jmin (visibleRight, ancestorArea.getRight());
            visibleBottom = juce::jmin (visibleBottom, ancestorArea.getBottom());
            if (visibleRight <= area.getX() || visibleBottom <= visibleTop)
                break;
        }

        const juce::Rectangle<int> visibleArea {
            area.getX(),
            visibleTop,
            juce::jmax (0, visibleRight - area.getX()),
            juce::jmax (0, visibleBottom - visibleTop)
        };
        const auto clipArea = visibleArea.translated (-area.getX(), -area.getY());
        const auto showing = isShowing() && ! clipArea.isEmpty();
        // Only when something changed. Every SetWindowPos and ShowWindow is a synchronous
        // message into the worker's message thread, and this was being called on every
        // poll tick — four times a second — with nothing to say, which is four interruptions
        // a second of a thread that is trying to draw a plug-in.
        if (area == placedArea && clipArea == placedClipArea && showing == placedShowing)
            return;
        const auto hwnd = reinterpret_cast<HWND> (static_cast<juce::pointer_sized_int> (child));
        if (area != placedArea)
            ::SetWindowPos (hwnd, nullptr, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                            SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
        if (clipArea != placedClipArea)
        {
            const auto region = ::CreateRectRgn (clipArea.getX(), clipArea.getY(),
                                                 clipArea.getRight(), clipArea.getBottom());
            if (::SetWindowRgn (hwnd, region, TRUE) == 0)
                ::DeleteObject (region);
        }
        if (showing != placedShowing)
            ::ShowWindow (hwnd, showing ? SW_SHOWNA : SW_HIDE);
        placedArea = area;
        placedClipArea = clipArea;
        placedShowing = showing;
       #endif
    }

    IsolatedPluginProxy& owner;
    std::unique_ptr<Watcher> watcher;
    juce::int64 hostWindow = 0;   // the peer the child was created in
    juce::int64 child = 0;        // the worker's window, 0 until it exists
    juce::Point<int> childPixelSize; // worker-reported VST3 content extent in native pixels
    juce::Point<int> measuredWindowPixelSize; // outer wrapper before Hostage corrects it
    juce::Rectangle<int> placedArea;   // what the child was last told, so it is not told again
    juce::Rectangle<int> placedClipArea; // visible slice after JUCE ancestor clipping
    bool placedShowing = false;
    int reportedStallMs = 0;
    double openRequestedMs = 0.0;
    bool readyReported = false;
    bool prewarmReported = false;
    juce::String failure;
};

juce::AudioProcessor::BusesProperties IsolatedPluginProxy::busesFor (const Metadata& metadata)
{
    BusesProperties result;
    if (metadata.inputs > 0)
        result = result.withInput ("Input", juce::AudioChannelSet::canonicalChannelSet (
            metadata.inputs), true);
    if (metadata.outputs > 0)
        result = result.withOutput ("Output", juce::AudioChannelSet::canonicalChannelSet (
            metadata.outputs), true);
    return result;
}

IsolatedPluginProxy::Metadata IsolatedPluginProxy::parseMetadata (const juce::var& value,
                                                                  juce::String& error)
{
    Metadata result;
    error.clear();
    if (! value.isObject() || ! (bool) value.getProperty ("ok", false))
    {
        error = value.getProperty ("error", "worker returned invalid metadata").toString();
        return result;
    }
    result.name = value.getProperty ("name", "Isolated plug-in").toString();
    result.inputs = juce::jlimit (0, static_cast<int> (maxSupportedChannels),
                                  (int) value.getProperty ("inputs", 0));
    result.outputs = juce::jlimit (0, static_cast<int> (maxSupportedChannels),
                                   (int) value.getProperty ("outputs", 0));
    result.acceptsMidi = value.getProperty ("acceptsMidi", false);
    result.producesMidi = value.getProperty ("producesMidi", false);
    result.midiEffect = value.getProperty ("midiEffect", false);
    result.hasEditor = value.getProperty ("hasEditor", false);
    result.supportsDouble = value.getProperty ("doublePrecision", false);
    result.crashDumpsAvailable = value.getProperty ("crashDumpsAvailable", false);
    result.crashDumpError = value.getProperty ("crashDumpError", {}).toString().substring (0, 512);
    result.workerBuildSha256 = value.getProperty ("workerBuildSha256", {}).toString().toLowerCase();
    result.latencySamples = juce::jmax (0, (int) value.getProperty ("latencySamples", 0));
    result.tailSeconds = juce::jmax (0.0, (double) value.getProperty ("tailSeconds", 0.0));

    if (const auto* programs = value.getProperty ("programNames", {}).getArray())
        for (int index = 0; index < programs->size(); ++index)
            result.programNames.push_back ((*programs)[index].toString().substring (0, 256));
    if (result.programNames.empty())
        result.programNames.emplace_back ("Default");
    result.currentProgram = juce::jlimit (
        0, static_cast<int> (result.programNames.size()) - 1,
        (int) value.getProperty ("currentProgram", 0));

    if (const auto* parameters = value.getProperty ("parameters", {}).getArray())
        for (const auto& item : *parameters)
        {
            ParameterMetadata parameter;
            parameter.index = (int) item.getProperty ("index", (int) result.parameters.size());
            parameter.id = item.getProperty ("id", juce::String (parameter.index)).toString();
            parameter.name = item.getProperty ("name", parameter.id).toString();
            parameter.group = item.getProperty ("group", {}).toString();
            parameter.label = item.getProperty ("label", {}).toString();
            parameter.value = juce::jlimit (0.0f, 1.0f,
                (float) item.getProperty ("value", 0.0));
            parameter.defaultValue = juce::jlimit (0.0f, 1.0f,
                (float) item.getProperty ("defaultValue", 0.0));
            parameter.steps = juce::jmax (2, (int) item.getProperty (
                "steps", juce::AudioProcessor::getDefaultNumParameterSteps()));
            parameter.discrete = item.getProperty ("discrete", false);
            parameter.automatable = item.getProperty ("automatable", true);
            result.parameters.push_back (std::move (parameter));
        }

    if (result.outputs == 0 && ! result.midiEffect)
        error = "isolated plug-in exposes neither audio output nor MIDI-effect output";
    return result;
}

IsolatedPluginProxy::IsolatedPluginProxy (Metadata metadataToUse,
                                          std::unique_ptr<Connection> connectionToUse,
                                          int initialBlockSize)
    : juce::AudioProcessor (busesFor (metadataToUse)), metadata (std::move (metadataToUse)),
      connection (std::move (connectionToUse)), programNames (metadata.programNames),
      currentProgram (metadata.currentProgram)
{
    // "Effect" here means pass the preceding block through when the worker is late. MIDI-only
    // effects need that policy just as much as audio inserts do; only instruments must fail
    // silent, including instruments that expose a sidechain input.
    const auto effect = ! metadata.instrument;
    blockBridge = std::make_unique<PluginWorkerBlockBridge> (
        connection->mapping->dataPlane(), effect,
        PluginWorkerBlockBridge::ChannelCounts {
            static_cast<juce::uint32> (metadata.inputs),
            static_cast<juce::uint32> (metadata.outputs) });
    blockBridge->setPipelineLatency (static_cast<juce::uint32> (initialBlockSize));
    remoteParameters.reserve (metadata.parameters.size());
    sentParameterRevisions.resize (metadata.parameters.size());
    pendingParameterEvents.resize (maxParameterEventsPerBlock);
    timedParameters->prepare (metadata.parameters.size());
    for (const auto& parameter : metadata.parameters)
    {
        auto* remote = new RemoteParameter (*this, parameter);
        addParameter (remote);
        remoteParameters.push_back (remote);
    }
    setLatencySamples (metadata.latencySamples + initialBlockSize);
}

IsolatedPluginProxy::~IsolatedPluginProxy()
{
    alive->store (false);
    if (connection == nullptr)
        return;
    logDiagnostic ("shutdown_requested");
    try
    {
        juce::MemoryBlock ignored;
        juce::String error;
        request (MessageType::shutdown, {}, MessageType::shutdown, ignored, 300, error);
    }
    catch (...) {}
    if (connection->process != nullptr && ! connection->process->waitForProcessToFinish (500))
        connection->process->kill();
}

void IsolatedPluginProxy::terminateWorker() noexcept
{
    controlFailed.store (true, std::memory_order_release);
    if (connection == nullptr || connection->process == nullptr)
        return;
    if (connection->process->isRunning())
    {
        const auto reason = static_cast<PluginWorkerBlockBridge::FailureReason> (
            workerFailureReason.load (std::memory_order_acquire));
        logDiagnostic ("failed_worker_terminated",
                       "the rack consumed this worker's failure edge; "
                           + PluginWorkerBlockBridge::failureReasonText (reason));
        connection->process->kill();
    }
    else
    {
        logDiagnostic ("worker_exited",
                       "exit code " + juce::String (connection->process->getExitCode()));
    }
}

void IsolatedPluginProxy::setFailSilent (bool silent) noexcept
{
    blockBridge->setFailSilent (silent);
}

double IsolatedPluginProxy::workerLoadPercent() const noexcept
{
    if (connection == nullptr || connection->mapping == nullptr || ! workerIsRunning()) return -1.0;
    const auto value = connection->mapping->dataPlane().getHeader()->processorLoad.load (std::memory_order_relaxed);
    return value == 0 ? -1.0 : (value - 1) * 0.1;
}

bool IsolatedPluginProxy::workerIsRunning() const noexcept
{
    return ! controlFailed.load (std::memory_order_acquire)
        && connection != nullptr && connection->process != nullptr
        && connection->process->isRunning();
}

void IsolatedPluginProxy::launchAsync (const juce::File& workerExecutable,
                                       const juce::File& temporaryDirectory,
                                       const juce::String& descriptionXml,
                                       double sampleRate, int blockSize,
                                       Completion completion)
{
    auto completionHolder = std::make_shared<Completion> (std::move (completion));
    const auto generation = static_cast<juce::uint32> (
        juce::Random::getSystemRandom().nextInt ({ 1, 0x7fffffff }));
    const auto diagnosticLog = LiveWorkerDiagnostics::currentFile (
        temporaryDirectory.getParentDirectory());
    const auto launched = juce::Thread::launch (juce::Thread::Priority::normal,
        [workerExecutable, temporaryDirectory, descriptionXml, sampleRate, blockSize,
         completionHolder, generation, diagnosticLog]() mutable
        {
            juce::String error;
            std::unique_ptr<juce::AudioProcessor> result;
            juce::String pluginName;
            LiveWorkerDiagnostics::append (diagnosticLog, "launch_requested", generation);
#if JUCE_WINDOWS || JUCE_LINUX || JUCE_MAC
            if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || blockSize <= 0
                || blockSize > static_cast<int> (maxSupportedFrames))
                error = "invalid live plug-in worker audio configuration";
            else if (! workerExecutable.existsAsFile())
                error = "live plug-in worker not found: " + workerExecutable.getFullPathName();
            else if (auto workerInput = workerExecutable.createInputStream(); workerInput == nullptr)
                error = "live plug-in worker could not be fingerprinted";
            else
            {
                const auto workerBuildSha256 = juce::SHA256 (*workerInput).toHexString();
                workerInput.reset();
                juce::PluginDescription description;
                const auto xml = juce::XmlDocument::parse (descriptionXml);
                if (xml == nullptr || ! description.loadFromXml (*xml))
                    error = "unreadable plug-in description";
                else
                {
                    pluginName = description.name;
                    DataPlaneConfig config;
                    // A DAW or audio device may re-prepare an existing graph with a larger block.
                    // Shared mappings cannot grow safely under a live worker, so reserve the
                    // protocol's declared ceiling once instead of turning that routine change
                    // into a false processor crash above the launch-time block size.
                    config.maxFrames = maxSupportedFrames;
                    config.maxInputChannels = static_cast<juce::uint32> (juce::jlimit (
                        0, static_cast<int> (maxSupportedChannels),
                        juce::jmax (description.numInputChannels, description.isInstrument ? 0 : 2)));
                    config.maxOutputChannels = static_cast<juce::uint32> (juce::jlimit (
                        1, static_cast<int> (maxSupportedChannels),
                        juce::jmax (description.numOutputChannels, 2)));
                    config.maxParameterEvents = maxParameterEventsPerBlock;
                    config.maxMidiBytes = maxSupportedMidiBytes;

                    auto connection = std::make_unique<Connection>();
                    connection->generation = generation;
                    connection->names = SharedMemoryNames::createUnique();
                    connection->mapping = std::make_unique<SharedDataPlaneMapping>();
                    connection->control = std::make_unique<PluginWorkerControlChannel>();
                    connection->job = std::make_unique<PluginWorkerJob>();
                    connection->process = std::make_unique<juce::ChildProcess>();
                    connection->diagnosticLog = diagnosticLog;
                    connection->pluginName = pluginName;
                    const auto jobName = connection->names.mapping + "-job";
                    const auto ipcReady =
                       #if JUCE_WINDOWS
                        connection->job->createHost (jobName, error) &&
                       #endif
                        connection->mapping->createHost (
                            connection->names, config, generation, error)
                        && connection->control->createHost (connection->names.controlPipe, error);
                    if (ipcReady)
                    {
                        if (! temporaryDirectory.createDirectory())
                            error = "could not create the plug-in worker staging directory";
                        else
                        {
                            const auto descriptionFile = temporaryDirectory.getChildFile (
                                "worker-description-" + juce::Uuid().toString() + ".xml");
                            if (! descriptionFile.replaceWithText (descriptionXml))
                                error = "could not stage the plug-in description for its worker";
                            else
                            {
                                juce::StringArray arguments;
                                arguments.add (workerExecutable.getFullPathName());
                                arguments.add ("--run");
                                arguments.add (juce::String (generation));
                                arguments.add (connection->names.mapping);
                                arguments.add (connection->names.inputReady);
                                arguments.add (connection->names.outputReady);
                                arguments.add (connection->names.controlPipe);
                                arguments.add (descriptionFile.getFullPathName());
                                arguments.add ("-");
                                arguments.add (juce::String (sampleRate, 8));
                                arguments.add (juce::String (blockSize));
                                arguments.add (jobName);
                                arguments.add (temporaryDirectory.getParentDirectory()
                                                   .getChildFile ("crash-dumps")
                                                   .getFullPathName());
                                arguments.add (workerBuildSha256);
                                arguments.add (juce::String (currentProcessId()));

                                if (! connection->process->start (arguments, 0))
                                    error = "could not launch the live plug-in worker";
                                else
                                {
                                    LiveWorkerDiagnostics::append (
                                        diagnosticLog, "process_started", generation, pluginName);
                                    const auto hello = connection->control->receive (15'000);
                                    if (! hello)
                                        error = hello.error.isNotEmpty() ? hello.error
                                                                        : "invalid worker handshake";
                                    else if (hello.message.type == MessageType::error)
                                    {
                                        juce::String jsonError;
                                        const auto json = decodeJsonPayload (hello.message, jsonError);
                                        error = jsonError.isNotEmpty() ? jsonError
                                            : json.getProperty ("error", "worker could not create plug-in").toString();
                                    }
                                    else if (hello.message.type != MessageType::createReply
                                             || ! belongsToGeneration (hello.message, generation))
                                        error = "invalid worker handshake";
                                    else
                                    {
                                        juce::String jsonError;
                                        const auto json = decodeJsonPayload (hello.message, jsonError);
                                        auto metadata = parseMetadata (json, jsonError);
                                        if (jsonError.isEmpty()
                                            && metadata.workerBuildSha256 != workerBuildSha256)
                                            jsonError = "live-worker build fingerprint mismatch";
                                        if (jsonError.isNotEmpty())
                                            error = jsonError;
                                        else
                                        {
                                            metadata.instrument = description.isInstrument;
                                            LiveWorkerDiagnostics::append (
                                                diagnosticLog, "worker_ready", generation,
                                                pluginName,
                                               #if JUCE_WINDOWS
                                                "Windows job limit "
                                                    + juce::String (PluginWorkerJob::
                                                        maximumAssociatedProcesses)
                                                    + " processes; minidumps "
                                               #else
                                                juce::String ("Linux process isolation; minidumps ")
                                               #endif
                                                    + (metadata.crashDumpsAvailable
                                                         ? juce::String ("ready")
                                                         : juce::String ("unavailable: ")
                                                             + metadata.crashDumpError)
                                                    + "; build "
                                                    + metadata.workerBuildSha256.substring (0, 12)
                                                    + "; "
                                                    + juce::String (metadata.inputs) + " inputs, "
                                                    + juce::String (metadata.outputs) + " outputs, "
                                                    + juce::String (static_cast<int> (
                                                        metadata.parameters.size()))
                                                    + " parameters");
                                            result.reset (new IsolatedPluginProxy (
                                                std::move (metadata), std::move (connection), blockSize));
                                        }
                                    }
                                }
                            }
                            descriptionFile.deleteFile();
                        }
                    }
                }
            }
#else
            juce::ignoreUnused (workerExecutable, temporaryDirectory, descriptionXml,
                                sampleRate, blockSize);
            error = "live plug-in isolation is unavailable on this platform";
#endif
            if (result == nullptr && error.isNotEmpty())
                LiveWorkerDiagnostics::append (diagnosticLog, "launch_failed", generation,
                                               pluginName, error);
            juce::MessageManager::callAsync (
                [completionHolder, result = std::move (result), error]() mutable
                {
                    (*completionHolder) (std::move (result), error);
                });
        });
    if (! launched)
    {
        LiveWorkerDiagnostics::append (diagnosticLog, "launch_thread_failed", generation,
                                       {}, "could not start the launch thread");
        juce::MessageManager::callAsync ([completionHolder]
        {
            (*completionHolder) (nullptr, "could not start the plug-in worker launch thread");
        });
    }
}

bool IsolatedPluginProxy::request (MessageType type, const juce::MemoryBlock& payload,
                                   MessageType expectedReply, juce::MemoryBlock& reply,
                                   int timeoutMs, juce::String& error, bool retryBusy)
{
    const juce::ScopedLock lock (requestLock);
    struct ActivityEndStamp
    {
        std::atomic<juce::int64>& destination;
        ~ActivityEndStamp()
        {
            destination.store (juce::Time::currentTimeMillis(), std::memory_order_release);
        }
    } activityEndStamp { lastControlActivityMs };
    lastControlActivityMs.store (juce::Time::currentTimeMillis(), std::memory_order_release);
    error.clear();
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    const auto remaining = [deadline]
    {
        return static_cast<int> (std::ceil (deadline - juce::Time::getMillisecondCounterHiRes()));
    };
    constexpr int busyRetryDelayMs = 100;
    bool loggedBusy = false;

    // The whole of `timeoutMs` is a budget, not one wait: a "busy:" reply spends a little of
    // it and tries again with a fresh request, and a reply to a request this side had already
    // given up on is discarded rather than mistaken for this one. Both are the worker being
    // slow, which is not the worker being dead — and only the deadline decides dead.
    for (;;)
    {
        if (connection == nullptr || connection->control == nullptr
            || connection->process == nullptr || ! connection->process->isRunning())
        {
            controlFailed.store (true, std::memory_order_release);
            error = "plug-in worker is not running";
            logDiagnostic ("control_unavailable", error);
            return false;
        }
        Message requestMessage;
        requestMessage.type = type;
        requestMessage.generation = connection->generation;
        requestMessage.requestId = nextRequestId.fetch_add (1, std::memory_order_relaxed);
        requestMessage.payload = payload;
        if (! connection->control->send (requestMessage, juce::jmax (1, remaining()), error))
        {
            controlFailed.store (true, std::memory_order_release);
            logDiagnostic ("control_send_failed", error);
            return false;
        }

        DecodeResult response;
        for (;;)
        {
            response = receiveWhileAnsweringWindowMessages (juce::jmax (1, remaining()));
            if (! response)
            {
                controlFailed.store (true, std::memory_order_release);
                error = response.error;
                logDiagnostic ("control_receive_failed",
                               error + " (message type " + juce::String ((int) type) + ", budget "
                                   + juce::String (timeoutMs) + " ms)");
                return false;
            }
            if (! belongsToGeneration (response.message, connection->generation))
            {
                controlFailed.store (true, std::memory_order_release);
                error = "stale or mismatched plug-in worker reply";
                logDiagnostic ("control_reply_mismatch", error + " (wrong generation)");
                return false;
            }
            if (response.message.requestId == requestMessage.requestId)
                break;
            if (response.message.requestId < requestMessage.requestId)
            {
                // Answered after its deadline. Nobody is waiting for it any more; the one
                // being waited for is still coming.
                logDiagnostic ("stale_reply_discarded",
                               "request " + juce::String (response.message.requestId)
                                   + " answered after its deadline");
                continue;
            }
            controlFailed.store (true, std::memory_order_release);
            error = "stale or mismatched plug-in worker reply";
            logDiagnostic ("control_reply_mismatch", error);
            return false;
        }

        if (response.message.type == MessageType::error)
        {
            juce::String jsonError;
            const auto json = decodeJsonPayload (response.message, jsonError);
            error = jsonError.isNotEmpty() ? jsonError
                                           : json.getProperty ("error", "worker operation failed").toString();
            if (retryBusy && error.startsWith ("busy:")
                && remaining() > busyRetryDelayMs * 2)
            {
                if (! loggedBusy)
                {
                    loggedBusy = true;
                    logDiagnostic ("worker_busy_retrying",
                                   error + " (message type " + juce::String ((int) type) + ")");
                }
                waitAnsweringWindowMessages (busyRetryDelayMs);
                continue;
            }
            logDiagnostic ("worker_operation_failed",
                           error + " (message type " + juce::String ((int) type) + ")");
            return false;
        }
        if (response.message.type != expectedReply)
        {
            controlFailed.store (true, std::memory_order_release);
            error = "unexpected plug-in worker reply";
            logDiagnostic ("control_reply_unexpected", error);
            return false;
        }
        reply = response.message.payload;
        return true;
    }
}

void IsolatedPluginProxy::logDiagnostic (const juce::String& event,
                                         const juce::String& detail) const
{
    if (connection != nullptr)
        LiveWorkerDiagnostics::append (connection->diagnosticLog, event,
                                       connection->generation, connection->pluginName, detail);
}

bool IsolatedPluginProxy::applyParameterValues (const juce::MemoryBlock& payload,
                                                 juce::String& error)
{
    Message message;
    message.payload = payload;
    const auto json = decodeJsonPayload (message, error);
    const auto programValue = json.getProperty ("currentProgram", {});
    const auto valuesValue = json.getProperty ("parameters", {});
    const auto* values = valuesValue.getArray();
    if (error.isNotEmpty() || ! json.isObject() || values == nullptr
        || (! programValue.isInt() && ! programValue.isInt64())
        || values->size() != static_cast<int> (remoteParameters.size()))
    {
        if (error.isEmpty())
            error = "plug-in worker returned an invalid parameter snapshot";
        return false;
    }

    for (int index = 0; index < values->size(); ++index)
    {
        const auto& value = values->getReference (index);
        if (! value.isInt() && ! value.isInt64() && ! value.isDouble() && ! value.isBool())
        {
            error = "plug-in worker returned a non-numeric parameter value";
            return false;
        }
    }

    for (int index = 0; index < values->size(); ++index)
    {
        auto* parameter = remoteParameters[static_cast<size_t> (index)];
        parameter->setFromWorker (static_cast<float> (static_cast<double> (
            values->getReference (index))));
    }
    currentProgram.store (juce::jlimit (0, static_cast<int> (programNames.size()) - 1,
                                        static_cast<int> (programValue)),
                          std::memory_order_release);
    return true;
}

bool IsolatedPluginProxy::flushParameterValues (int timeoutMs, juce::String& error)
{
    const juce::ScopedLock stateGuard (requestLock);
    juce::Array<juce::var> edits;
    std::vector<ParameterEvent> pending;
    for (auto* parameter : remoteParameters)
    {
        const auto command = parameter->hostCommand();
        if (command.revision == parameter->flushedRevision)
            continue;
        pending.push_back (command);
        juce::Array<juce::var> entry { static_cast<int> (command.parameterIndex),
                                      static_cast<juce::int64> (command.revision),
                                      command.normalizedValue };
        edits.add (juce::var (entry));
    }
    if (pending.empty())
        return true;

    auto* object = new juce::DynamicObject();
    object->setProperty ("edits", edits);
    juce::MemoryBlock reply;
    if (! request (MessageType::setParameter, jsonPayload (juce::var (object)),
                   MessageType::setParameter, reply, timeoutMs, error))
        return false;
    for (const auto& edit : pending)
        remoteParameters[edit.parameterIndex]->flushedRevision = edit.revision;
    return true;
}

bool IsolatedPluginProxy::requestAndSyncParameters (MessageType type,
                                                     const juce::MemoryBlock& payload,
                                                     int timeoutMs, juce::String& error)
{
    juce::MemoryBlock reply;
    if (! flushParameterValues (timeoutMs, error)
        || ! request (type, payload, type, reply, timeoutMs, error))
        return false;
    return applyParameterValues (reply, error);
}

void IsolatedPluginProxy::requestOrThrow (MessageType type, const juce::MemoryBlock& payload,
                                          MessageType expectedReply, int timeoutMs)
{
    juce::MemoryBlock ignored;
    juce::String error;
    if (! request (type, payload, expectedReply, ignored, timeoutMs, error))
        throwFailure (error);
}

void IsolatedPluginProxy::prepareToPlay (double sampleRate, int blockSize)
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || blockSize <= 0
        || blockSize > static_cast<int> (
            connection->mapping->dataPlane().getHeader()->config.maxFrames))
        throwFailure ("audio block exceeds the live-worker mapping");
    auto* object = new juce::DynamicObject();
    object->setProperty ("sampleRate", sampleRate);
    object->setProperty ("blockSize", blockSize);
    requestOrThrow (MessageType::prepare, jsonPayload (juce::var (object)),
                    MessageType::prepare, 5000);
    blockBridge->setPipelineLatency (static_cast<juce::uint32> (blockSize));
    setLatencySamples (metadata.latencySamples + blockSize);
    // Seed the fallback now, while the worker's message thread is certainly free: the first
    // session save can otherwise land while an editor is being built, with nothing to hand
    // it but a failure.
    if (! hasLastKnownState)
        refreshStateCache();
}

void IsolatedPluginProxy::releaseResources()
{
    juce::MemoryBlock reply;
    juce::String error;
    request (MessageType::release, {}, MessageType::release, reply, 1000, error);
}

void IsolatedPluginProxy::reset()
{
    juce::String error;
    if (! requestAndSyncParameters (MessageType::reset, {}, 1000, error))
        throwFailure (error);
}

void IsolatedPluginProxy::setNonRealtime (bool nonRealtime) noexcept
{
    juce::AudioProcessor::setNonRealtime (nonRealtime);

    // The rack guard calls this before EVERY audio block, to keep the vendor processor's
    // mode in step with the graph. For an in-process plug-in that is a flag write. For
    // this proxy it was a synchronous pipe round-trip on the audio thread, every block,
    // with a 500 ms budget — invisible while the worker's message thread was idle, and the
    // whole of the "slow motion" once that thread had a plug-in window to draw: each block
    // waited for the worker to say it was busy, the audio thread stalled, and everything
    // behind the request lock stalled with it. The worker is told once, and again only when
    // the answer changes, which is a render-mode switch and never per block.
    const int wanted = nonRealtime ? 1 : 0;
    if (lastSentNonRealtime.exchange (wanted, std::memory_order_acq_rel) == wanted)
        return;
    try
    {
        juce::MemoryBlock payload (1, false);
        *static_cast<juce::uint8*> (payload.getData()) = static_cast<juce::uint8> (wanted);
        juce::MemoryBlock reply;
        juce::String error;
        request (MessageType::setNonRealtime, payload, MessageType::setNonRealtime,
                 reply, 500, error);
    }
    catch (...) {}
}

std::span<const ParameterEvent> IsolatedPluginProxy::collectParameterEvents() noexcept
{
    if (remoteParameters.empty() || pendingParameterEvents.empty())
        return {};

    size_t count = 0;
    size_t inspected = 0;
    while (inspected < juce::jmin (remoteParameters.size(), maxParameterInspectionsPerBlock)
           && count < pendingParameterEvents.size())
    {
        const auto index = parameterScanCursor;
        parameterScanCursor = (parameterScanCursor + 1) % remoteParameters.size();
        ++inspected;
        const auto command = remoteParameters[index]->hostCommand();
        if (command.revision == sentParameterRevisions[index])
            continue;
        pendingParameterEvents[count++] = command;
        // Mark only events that fit this block as sent. The round-robin cursor resumes after
        // the last emitted parameter, so an inventory larger than the shared-memory capacity
        // is delivered over later blocks without losing or starving its high indexes.
        sentParameterRevisions[index] = command.revision;
    }
    for (const auto& point : timedParameters->finish())
    {
        auto& parameter = *remoteParameters[static_cast<size_t> (point.parameter)];
        parameter.setValue (point.value);
        // If even the worker's wire limit is exhausted, the ordinary revision
        // scan delivers the final value on a later block.
        if (count == pendingParameterEvents.size())
            continue;
        auto event = parameter.hostCommand();
        event.sampleOffset = static_cast<juce::uint32> (point.offset);
        pendingParameterEvents[count++] = event;
        sentParameterRevisions[static_cast<size_t> (point.parameter)] = event.revision;
    }
    std::sort(pendingParameterEvents.begin(),pendingParameterEvents.begin()+count,[](const auto& a,const auto& b){
        if(a.sampleOffset!=b.sampleOffset)return a.sampleOffset<b.sampleOffset;
        if(a.parameterIndex!=b.parameterIndex)return a.parameterIndex<b.parameterIndex;
        return a.revision<b.revision;
    });
    return { pendingParameterEvents.data(), count };
}

PluginWorkerBlockBridge::TransportState IsolatedPluginProxy::captureTransport() const noexcept
{
    PluginWorkerBlockBridge::TransportState result;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
        {
            if (const auto samples = position->getTimeInSamples())
            {
                result.samplePosition = *samples;
                result.flags |= transportSamplePositionValid;
            }
            if (const auto ppq = position->getPpqPosition())
            {
                result.ppqPosition = *ppq;
                result.flags |= transportPpqValid;
            }
            if (const auto bpm = position->getBpm())
            {
                result.bpm = *bpm;
                result.flags |= transportBpmValid;
            }
            if (position->getIsPlaying()) result.flags |= transportPlaying;
            if (position->getIsRecording()) result.flags |= transportRecording;
            if (position->getIsLooping()) result.flags |= transportLooping;
        }
    return result;
}

void IsolatedPluginProxy::applyWorkerParameterEvents (const PluginWorkerBlockBridge::Result& result) noexcept
{
    if (! result.workerOutputUsed || result.outputParameterEvents == 0)
        return;
    const auto block = connection->mapping->dataPlane().slotForSequence (result.renderedSequence);
    const auto events = block.outputParameterCapacity();
    for (juce::uint32 index = 0; index < result.outputParameterEvents; ++index)
        if (events[index].parameterIndex < remoteParameters.size())
            remoteParameters[events[index].parameterIndex]->setFromWorker (
                events[index].normalizedValue);
}

template <typename Sample>
void IsolatedPluginProxy::process (juce::AudioBuffer<Sample>& audio, juce::MidiBuffer& midi)
{
    const auto result = blockBridge->process (
        audio, midi, collectParameterEvents(), captureTransport(),
        [this] { return connection->mapping->waitForOutput (0) == WaitResult::signalled; },
        [this] { return connection->mapping->signalInputReady(); });
    applyWorkerParameterEvents (result);
    if (result.workerFailed)
    {
        workerFailureReason.store (static_cast<int> (result.failureReason),
                                   std::memory_order_release);
        throwFailure ("live plug-in worker crashed, disconnected or missed its deadline");
    }
}

void IsolatedPluginProxy::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    process (audio, midi);
}

void IsolatedPluginProxy::processBlock (juce::AudioBuffer<double>& audio, juce::MidiBuffer& midi)
{
    process (audio, midi);
}

const juce::String IsolatedPluginProxy::getName() const { return metadata.name; }
bool IsolatedPluginProxy::acceptsMidi() const { return metadata.acceptsMidi; }
bool IsolatedPluginProxy::producesMidi() const { return metadata.producesMidi; }
bool IsolatedPluginProxy::isMidiEffect() const { return metadata.midiEffect; }
bool IsolatedPluginProxy::supportsDoublePrecisionProcessing() const { return metadata.supportsDouble; }
double IsolatedPluginProxy::getTailLengthSeconds() const { return metadata.tailSeconds; }
bool IsolatedPluginProxy::hasEditor() const { return metadata.hasEditor; }

int IsolatedPluginProxy::getNumPrograms()
{
    const juce::ScopedLock lock (programLock);
    return static_cast<int> (programNames.size());
}

int IsolatedPluginProxy::getCurrentProgram()
{
    return currentProgram.load (std::memory_order_acquire);
}

void IsolatedPluginProxy::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;
    auto* object = new juce::DynamicObject();
    object->setProperty ("index", index);
    juce::String error;
    if (! requestAndSyncParameters (MessageType::setProgram, jsonPayload (juce::var (object)),
                                    3000, error))
        throwFailure (error);
}

const juce::String IsolatedPluginProxy::getProgramName (int index)
{
    const juce::ScopedLock lock (programLock);
    return juce::isPositiveAndBelow (index, static_cast<int> (programNames.size()))
         ? programNames[static_cast<size_t> (index)] : juce::String();
}

void IsolatedPluginProxy::changeProgramName (int index, const juce::String& name)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;
    auto* object = new juce::DynamicObject();
    object->setProperty ("index", index);
    object->setProperty ("name", name.substring (0, 256));
    requestOrThrow (MessageType::changeProgramName, jsonPayload (juce::var (object)),
                    MessageType::changeProgramName, 3000);
    const juce::ScopedLock lock (programLock);
    programNames[static_cast<size_t> (index)] = name.substring (0, 256);
}

juce::String IsolatedPluginProxy::parameterText (int index, float value, int maximumLength)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("index", index);
    object->setProperty ("value", juce::jlimit (0.0f, 1.0f, value));
    object->setProperty ("maximumLength", juce::jlimit (1, 4096, maximumLength));
    // A label is decoration. The worker is told to wait almost no time for its message
    // thread — a busy plug-in costs a blank label, not the 400 ms per label that froze the
    // host in bursts of five while Spire's window was working — and the budget here is
    // short for the same reason.
    object->setProperty ("pickUpMs", 40);
    juce::MemoryBlock reply;
    juce::String error;
    // One label is short, but a rack asks for hundreds in a row: with Surge XT's window busy,
    // 250 ms of retries for each froze the host for over a minute. So a busy plug-in is not
    // asked again at once, and after one refusal its labels are plain numbers for a second.
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const bool asking = now >= parameterTextRetryAtMs.load (std::memory_order_relaxed);
    const bool answered = asking
        && request (MessageType::parameterText, jsonPayload (juce::var (object)),
                    MessageType::parameterText, reply, 250, error, false);
    if (asking && ! answered)
        parameterTextRetryAtMs.store (juce::Time::getMillisecondCounterHiRes() + 1000.0,
                                      std::memory_order_relaxed);
    if (answered)
    {
        Message message;
        message.payload = reply;
        juce::String jsonError;
        const auto json = decodeJsonPayload (message, jsonError);
        if (jsonError.isEmpty())
            return json.getProperty ("text", {}).toString().substring (
                0, juce::jlimit (1, 4096, maximumLength));
    }
    return juce::String (value, 6).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
}

float IsolatedPluginProxy::parameterValueFromText (int index, const juce::String& text)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("index", index);
    object->setProperty ("text", text.substring (0, 4096));
    object->setProperty ("pickUpMs", 40);
    juce::MemoryBlock reply;
    juce::String error;
    if (request (MessageType::parameterValueFromText, jsonPayload (juce::var (object)),
                 MessageType::parameterValueFromText, reply, 300, error))
    {
        Message message;
        message.payload = reply;
        juce::String jsonError;
        const auto json = decodeJsonPayload (message, jsonError);
        if (jsonError.isEmpty())
            return juce::jlimit (0.0f, 1.0f,
                                 (float) json.getProperty ("value", 0.0));
    }
    return juce::jlimit (0.0f, 1.0f, text.getFloatValue());
}

juce::AudioProcessorEditor* IsolatedPluginProxy::createEditor()
{
    return metadata.hasEditor ? new RemoteEditor (*this) : nullptr;
}

bool IsolatedPluginProxy::prewarmEditorIfIdle (int quietMs) noexcept
{
    if (! metadata.hasEditor)
        return true;
    try
    {
        // Re-check under the same recursive lock used by request(). If another control call was
        // in flight while the timer fired, its completion stamp wins and this attempt backs off.
        const juce::ScopedLock lock (requestLock);
        if (juce::Time::currentTimeMillis()
                - lastControlActivityMs.load (std::memory_order_acquire)
            < juce::jmax (0, quietMs))
            return false;

        juce::MemoryBlock reply;
        juce::String error;
        return request (MessageType::editorPrewarm, {}, MessageType::editorPrewarm,
                        reply, 1000, error);
    }
    catch (...) { return true; }
}

bool IsolatedPluginProxy::sendEditorOpen (juce::int64 hostWindow)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("hostWindow", hostWindow);
    juce::MemoryBlock reply;
    juce::String error;
    // Acknowledged the moment the worker has STARTED; the build itself is not waited for.
    const auto accepted = request (MessageType::editorOpen, jsonPayload (juce::var (object)),
                                   MessageType::editorOpen, reply, 3000, error);
    if (accepted)
        logDiagnostic ("editor_open_requested", "worker accepted the new parent");
    return accepted;
}

bool IsolatedPluginProxy::sendEditorStatus (juce::String& stateOut, juce::int64& nativeHandleOut,
                                            int& widthOut, int& heightOut, int& stallMsOut,
                                            int& workerOpenMsOut, bool& reusedOut,
                                            int& prewarmMsOut, bool& prewarmedOut)
{
    stateOut.clear();
    nativeHandleOut = 0;
    widthOut = heightOut = stallMsOut = workerOpenMsOut = prewarmMsOut = 0;
    reusedOut = false;
    prewarmedOut = false;
    juce::MemoryBlock reply;
    juce::String error;
    if (! request (MessageType::editorResize, {}, MessageType::editorResize, reply, 1000, error))
        return false;
    Message message;
    message.payload = reply;
    juce::String jsonError;
    const auto json = decodeJsonPayload (message, jsonError);
    if (jsonError.isNotEmpty() || ! json.isObject())
        return false;
    stateOut = json.getProperty ("state", "idle").toString();
    nativeHandleOut = (juce::int64) json.getProperty ("hwnd", 0);
    widthOut = (int) json.getProperty ("width", 0);
    heightOut = (int) json.getProperty ("height", 0);
    stallMsOut = (int) json.getProperty ("stallMs", 0);
    workerOpenMsOut = (int) json.getProperty ("openDurationMs", 0);
    reusedOut = (bool) json.getProperty ("reused", false);
    prewarmMsOut = (int) json.getProperty ("prewarmDurationMs", 0);
    prewarmedOut = (bool) json.getProperty ("prewarmed", false);
    return true;
}

void IsolatedPluginProxy::waitAnsweringWindowMessages (int milliseconds)
{
   #if JUCE_WINDOWS
    // The same discipline as the receive below, for a plain delay: on the message thread,
    // sent window messages are answered the moment they arrive; nothing queued runs.
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread())
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + milliseconds;
        for (;;)
        {
            const auto left = static_cast<int> (std::ceil (until - juce::Time::getMillisecondCounterHiRes()));
            if (left <= 0)
                return;
            if (MsgWaitForMultipleObjectsEx (0, nullptr, static_cast<DWORD> (left), QS_SENDMESSAGE, 0)
                    != WAIT_OBJECT_0)
                return;
            MSG message;
            PeekMessageW (&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        }
    }
   #endif
    juce::Thread::sleep (milliseconds);
}

DecodeResult
IsolatedPluginProxy::receiveWhileAnsweringWindowMessages (int timeoutMs)
{
   #if JUCE_WINDOWS
    // The worker's editor is a child of a Hostage window, and Windows delivers some messages
    // about a child to its ancestors SYNCHRONOUSLY — WM_PARENTNOTIFY as it is created,
    // WM_MOUSEACTIVATE and WM_SETCURSOR as the user reaches it — blocking the worker's
    // thread until Hostage's message thread answers. If that thread is the one waiting here,
    // it must keep answering or the two block each other until this times out and a
    // healthy worker is declared dead. So on the message thread the pipe is read by a helper
    // thread while this one waits with MsgWaitForMultipleObjectsEx for EITHER the reply or a
    // pending sent message, and answers the latter with PeekMessage(PM_QS_SENDMESSAGE |
    // PM_NOREMOVE): sent messages only, delivered the instant they arrive, nothing queued —
    // no timers, no paint, no re-entry into another request. Other threads read directly.
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread())
    {
        DecodeResult result;
        HANDLE done = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        if (done != nullptr)
        {
            std::thread reader ([&]
            {
                result = connection->control->receive (timeoutMs);
                SetEvent (done);
            });
            for (;;)
            {
                const auto wait = MsgWaitForMultipleObjectsEx (1, &done, INFINITE, QS_SENDMESSAGE, 0);
                if (wait == WAIT_OBJECT_0 + 1)
                {
                    MSG message;
                    PeekMessageW (&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
                    continue;
                }
                break;      // the reply, or a wait failure — either way the reader ends by itself
            }
            reader.join();
            CloseHandle (done);
            return result;
        }
    }
   #endif
    return connection->control->receive (timeoutMs);
}

void IsolatedPluginProxy::sendEditorClose() noexcept
{
    try
    {
        juce::MemoryBlock reply;
        juce::String error;
        if (! request (MessageType::editorClose, {}, MessageType::editorClose,
                       reply, 3000, error))
            logDiagnostic ("editor_close_failed", error);
    }
    catch (...) {}
}

bool IsolatedPluginProxy::readFreshState (juce::MemoryBlock& state, juce::String& error)
{
    const juce::ScopedLock stateGuard (requestLock);
    if (! flushParameterValues (3000, error)
        || ! request (MessageType::getState, {}, MessageType::stateReply, state, 3000, error))
        return false;
    lastKnownState = state;
    hasLastKnownState = true;
    return true;
}

void IsolatedPluginProxy::getStateInformation (juce::MemoryBlock& state)
{
    const juce::ScopedLock stateGuard (requestLock);
    lastStateFromCache.store (false);
    juce::String error;
    juce::MemoryBlock getStatePayload;
    if (hasLastKnownState)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("pickUpMs", 40);
        getStatePayload = jsonPayload (juce::var (object));
    }
    // Deliver outstanding host edits. The worker owns everything changed in its editor.
    if (flushParameterValues (3000, error)
        && request (MessageType::getState, getStatePayload, MessageType::stateReply,
                    state, 3000, error, ! hasLastKnownState))
    {
        lastKnownState = state;
        hasLastKnownState = true;
        return;
    }
    // A worker whose message thread is busy — building its editor, which can take longer
    // than this budget — is not a dead worker, and throwing here would tell the rack guard
    // it was. The session save that asked gets the last state this side saw; the next save
    // gets the real one.
    if (error.startsWith ("busy:") && hasLastKnownState)
    {
        state = lastKnownState;
        lastStateFromCache.store (true);
        logDiagnostic ("state_from_cache", error);
        return;
    }
    throwFailure (error);
}

void IsolatedPluginProxy::setStateInformation (const void* data, int size)
{
    const juce::ScopedLock stateGuard (requestLock);
    juce::MemoryBlock payload;
    if (data != nullptr && size > 0)
        payload.append (data, static_cast<size_t> (size));
    juce::String error;
    if (! requestAndSyncParameters (MessageType::setState, payload, 3000, error))
        throwFailure (error);
    lastKnownState = payload;
    hasLastKnownState = true;
}

void IsolatedPluginProxy::refreshStateCache() noexcept
{
    const juce::ScopedLock stateGuard (requestLock);
    try
    {
        juce::MemoryBlock state;
        juce::String error;
        if (request (MessageType::getState, {}, MessageType::stateReply, state, 3000, error))
        {
            lastKnownState = state;
            hasLastKnownState = true;
        }
    }
    catch (...) {}
}

std::shared_ptr<std::atomic<float>> IsolatedPluginProxy::parameterMirror(int index)const
{
    return juce::isPositiveAndBelow(index,(int)remoteParameters.size())?remoteParameters[(size_t)index]->mirror():nullptr;
}

juce::StringArray IsolatedPluginProxy::drumNames()
{
    juce::MemoryBlock reply;juce::String error;
    juce::StringArray result;
    if(request(MessageType::getDrumNames,{},MessageType::getDrumNames,reply,800,error))
    {
        Message msg;msg.payload=reply;
        const auto names=decodeJsonPayload(msg,error);
        if(auto* array=names.getArray())for(const auto& name:*array)result.add(name.toString());
    }
    return result;
}

bool IsolatedPluginProxy::refreshProgramList()
{
    juce::MemoryBlock reply;
    juce::String error;
    if (! request (MessageType::getPrograms, {}, MessageType::getPrograms, reply, 5000, error))
        return false;
    Message message;
    message.payload = reply;
    const auto json = decodeJsonPayload (message, error);
    const auto namesValue = json.getProperty ("programNames", {});
    const auto* names = namesValue.getArray();
    if (error.isNotEmpty() || names == nullptr || names->isEmpty()) return false;
    std::vector<juce::String> refreshed;
    for (const auto& name : *names)
    {
        if (! name.isString()) return false;
        refreshed.push_back (name.toString().substring (0, 256));
    }
    const juce::ScopedLock lock (programLock);
    programNames = std::move (refreshed);
    currentProgram.store (juce::jlimit (0, static_cast<int> (programNames.size()) - 1,
                                       static_cast<int> (json.getProperty ("currentProgram", 0))));
    return true;
}

bool IsolatedPluginProxy::applyVstPreset (const juce::File& presetFile)
{
    if (! presetFile.existsAsFile())
        return false;
    const auto values = [this]
    {
        std::vector<float> out;
        for (auto* parameter : getParameters()) out.push_back (parameter->getValue());
        return out;
    };
    const auto differing = [] (const std::vector<float>& a, const std::vector<float>& b)
    {
        int count = 0;
        for (size_t i = 0; i < juce::jmin (a.size(), b.size()); ++i)
            count += std::abs (a[i] - b[i]) > 1.0e-5f ? 1 : 0;
        return count;
    };
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto before = values();
    auto* object = new juce::DynamicObject();
    object->setProperty ("path", presetFile.getFullPathName());
    juce::String error;
    const auto applied = requestAndSyncParameters (MessageType::applyVstPreset,
                                                   jsonPayload (juce::var (object)), 5000, error);
    if (applied)
        refreshStateCache();    // the cached state just went stale; best effort, never fatal

    // A preset the host reports as loaded while the plug-in keeps playing the old sound is
    // invisible from here unless it is written down: what changed at once, and whether it
    // stayed changed a few seconds later (a plug-in's own editor can write its sound back).
    const auto after = values();
    const auto changed = differing (before, after);
    logDiagnostic (applied ? "preset_applied" : "preset_refused",
                   presetFile.getFileName() + "; " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - started))
                     + " ms; " + juce::String (changed) + " of " + juce::String ((int) after.size())
                     + " parameters changed" + (error.isNotEmpty() ? "; " + error : juce::String()));
    if (applied && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        juce::Timer::callAfterDelay (3000, [this, flag = alive, before, after, values, differing,
                                            name = presetFile.getFileName()]
        {
            if (! flag->load()) return;
            const auto now = values();
            int reverted = 0;
            for (size_t i = 0; i < juce::jmin (now.size(), juce::jmin (before.size(), after.size())); ++i)
                reverted += std::abs (after[i] - before[i]) > 1.0e-5f && std::abs (now[i] - before[i]) <= 1.0e-5f ? 1 : 0;
            logDiagnostic ("preset_followup", name + ": 3 s later " + juce::String (differing (after, now))
                             + " parameters moved since the load, " + juce::String (reverted)
                             + " of them back to the previous sound");
        });
    return applied;
}

[[noreturn]] void IsolatedPluginProxy::throwFailure (const juce::String& error)
{
    throw std::runtime_error (error.toStdString());
}

} // namespace conspire::host
