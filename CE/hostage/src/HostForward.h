#pragma once
//
// HostForward.h — every type HostService.h names that is not ported yet, declared and no more,
// with who ports it. PORTING.md ("Types the header only declares") says the same in a table.
//
// A port that defines one of these keeps the name and the namespace given here. Four of them were
// nested in a class (Owner::Name) and cannot be declared from outside it, so they are lifted to
// the namespace under a name of their own; the class that owned one brings it back with a
// `using` (InstrumentRackHost: `using ShowCapture = RackShowCapture;`).

#include <cm/MidiMessage.h>

#include <functional>
#include <memory>
#include <string>

// -- the rack (CE/core/rack, namespace cr) -------------------------------------------------------
namespace cr
{
class RackHost;         // InstrumentRackHost: the rack, its graph and its engine
class Processor;        // the old AudioProcessor: a hosted plug-in, an effect, a test instrument
class MidiInputHolds;   // MidiInputHolds.h, ported by the rack
class Graph;            // what the old AudioProcessorGraph was: the rack's render (getGraph())
class Parameter;        // the old AudioProcessorParameter: one parameter of a hosted plug-in

// The rack's data model (cr/RackModel.h, the rack port): the document the rack keeps matched.
struct RackPart;
struct EffectSlot;
struct ControlBinding;
struct ControlSlot;
struct ControlPage;
struct Macro;
struct Performance;
}

// -- audio (CE/core/audio, namespace ca) ---------------------------------------------------------
namespace ca
{
class AudioSystem;      // the old AudioDeviceManager: lists and opens devices
class AudioDevice;      // the device it opened
class AudioCallback;    // what an open device runs (the old AudioIODeviceCallback)
struct AudioSetup;      // the old AudioDeviceManager::AudioDeviceSetup
}

// -- licensing (CE/core/licensing, namespace cl) is ported: HostService.h includes it. ---------

namespace conspire::host
{
/** Where a hardware part's MIDI goes (the old MidiSendProcessor::Sink). The rack's
    MidiSendProcessor takes this type. */
using MidiSink = std::function<void (const cm::MidiBuffer&)>;

/** The rack: InstrumentRackHost keeps its name and public methods (cr::RackHost is its class;
    `using InstrumentRackHost = cr::RackHost;` where the rack lands). */
using InstrumentRackHost = cr::RackHost;
struct RackShowCapture;                 // was InstrumentRackHost::ShowCapture

// The rack's data model is the rack's (cr/RackModel.h); HoSTage uses its names unchanged.
using cr::RackPart;
using cr::EffectSlot;
using cr::ControlBinding;
using cr::ControlSlot;
using cr::ControlPage;
using cr::Macro;
using cr::Performance;

// What the old RackModel.h typed and cr::Performance carries as plain cv::Value (the performance
// system, the modulation sources, the takes, the audition settings). HoSTage reads them typed, so
// they are typed here, on HoSTage's side: RackModelExtras.h, owner the rack-model port (PORTING.md).
struct PerformanceTake;
struct PresetAuditionSettings;
struct ModulationRoute;
struct MidiLfo;
struct EnvelopeGenerator;
struct MsegGenerator;
struct RandomModulator;

// Audio-side pieces of HoSTage itself (StandaloneAudioContinuity.h, InputSignalProbe.h,
// AudioLoopbackProbe.h, SnapshotStore.h): device callbacks and audio files. Owner: the audio port.
class StandaloneOutputGate;
class SilentRackClock;
class InputSignalProbe;
class AudioLoopbackProbe;
class SnapshotStore;

// The plug-in catalogue and scanner (PluginCatalog.h, PluginScannerCoordinator.h). Owner: the
// worker port (the scanner is the out-of-process worker's other half).
class PluginCatalog;
struct PluginClassRecord;
class PluginScannerCoordinator;

// The library (Library.h, LibraryStore.h): data and SQLite-free storage. Owner: the library port.
class Library;
class LibraryStore;
struct LibraryRecord;
struct LibraryQuery;
struct LibrarySyncReport;               // was LibraryStore::SyncReport
struct SonicProfile;
struct ModuleRecord;
struct SoundMatch;
using LibraryAvailability = std::function<bool (const LibraryRecord&)>;   // as Library.h has it

// The parameter model (ParameterModel.h). Pure logic over RackModel; owner: the rack-model port.
struct ParameterDescriptor;
struct ParameterInventory;
class PartParameterSync;

// Hardware parts (HardwarePageProfile.h, HardwareDiscovery.h over the device-profile engine,
// SetlistSoundcheck.h over RackModel). Owner: the hardware port, after core/deviceprofile.
class HardwarePageProfile;
struct HardwarePageControl;             // was HardwarePageProfile::Control
class HardwareDiscovery;

// The network pieces (TabletRemote.h, BandFollower.h): a small HTTP server and client on their
// own threads. Owner: whoever writes our TCP socket (co has UDP only).
class TabletRemote;
class BandFollower;

// Not in the header's includes before; named by its declarations (FeedbackFinder.h).
class FeedbackFinder;

// The editor pane's picture of a plug-in's window (the old Image, offered by the pane). Owner:
// the editor-pane port (the GUI side of the worker).
struct EditorImage;
}

// The performance system (CE/src/Performance): pattern model, transport, engine, capture.
// Owner: the performance port (with the rack: the engine runs inside it).
namespace conspire::perf
{
class PerformanceEngine;
struct CapturedMidiEvent;               // was MidiCaptureJournal::Event
struct Scene;
struct Arrangement;
struct Lane;
struct Microtuning;
struct MidiFxSettings;
struct BackingStem;
struct ShowOscCue;
struct ShowMidiCue;
enum class Quantize : int;              // its port must say `: int` too
}

namespace conspire::practice { class Session; }          // PracticeSession.h (with its .cpp)
namespace conspire::handshake { struct Rules; }          // SysexHandshake.h (with RackModel)
namespace conspire::player { struct Template; struct Request; }   // PlayerCreator.h
namespace conspire::product { struct Request; }                   // ProductBuilder.h
