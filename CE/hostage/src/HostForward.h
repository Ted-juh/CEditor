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

// -- the rack (CE/core/rack, namespace cr): ported, its headers are included -----------------
#include "cr/RackHost.h"
#include "cr/Parameter.h"
#include "cr/MidiInputHolds.h"
#include "cr/RackModel.h"
#include "cr/PatternModel.h"
#include "cr/Quantize.h"
#include "cr/Microtuning.h"

// -- audio (CE/core/audio, namespace ca): ported, its header is included ---------------------
#include "ca/AudioSystem.h"

// -- licensing (CE/core/licensing, namespace cl) is ported: HostService.h includes it. ---------

namespace conspire::host
{
/** Where a hardware part's MIDI goes (the old MidiSendProcessor::Sink). The rack's
    MidiSendProcessor takes this type. */
using MidiSink = std::function<void (const cm::MidiBuffer&)>;

/** The rack: InstrumentRackHost keeps its name and public methods (cr::RackHost is its class). */
using InstrumentRackHost = cr::RackHost;
using cr::RackShowCapture;

// The rack's data model is the rack's (cr/RackModel.h); HoSTage uses its names unchanged.
using cr::RackPart;
using cr::EffectSlot;
using cr::ControlBinding;
using cr::ControlSlot;
using cr::ControlPage;
using cr::Macro;
using cr::Performance;
using cr::PerformanceTake;
using cr::PresetAuditionSettings;
using cr::ModulationRoute;
using cr::MidiLfo;
using cr::EnvelopeGenerator;
using cr::MsegGenerator;
using cr::RandomModulator;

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
// own threads, on co's TCP socket (co/Tcp.h).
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
// The pattern model, Scene, Arrangement, Lane, Microtuning, MidiFxSettings, BackingStem and Quantize
// are the rack's (cr/PatternModel.h and its neighbours, in conspire::perf), included above.
// The performance system is CE/core/perf (cp_perf): PerformanceEngine, CapturedMidiEvent (was
// MidiCaptureJournal::Event), practice::Session. Declared here; HostServiceAll.h includes them.
namespace conspire::perf
{
class EngineHook;   // cp/RackStages.h: runs the engine each block, and sends its MIDI clock
class PerformanceEngine;
struct CapturedMidiEvent;
}

namespace conspire::practice { class Session; }
namespace conspire::player { struct Template; struct Request; }   // PlayerCreator.h
namespace conspire::product { struct Request; }                   // ProductBuilder.h
