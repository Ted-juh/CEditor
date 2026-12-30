// Bridge.h — how the C++ side of CONspire and its page talk, with no framework under it.
//
// The page sends an event with a name and a JSON payload; the program sends events back the same
// way. On the page the bridge is window.__conspire__ (PageShim.h); here it is this class, which
// knows nothing of the web view: the program gives it a function that runs a script in the page
// and a function that runs work on the main thread, and the tests give it their own.

#pragma once

#include "cv/Value.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace conspire
{

class Bridge
{
public:
    using Handler = std::function<void (const cv::Value& payload)>;
    using RunScript = std::function<void (const std::string& script)>;
    using Post = std::function<void (std::function<void()>)>;

    // runScript is called on the main thread only. post runs work on the main thread; without one
    // the work runs at once, which is what a test wants.
    Bridge (RunScript runScript, Post post = {});
    ~Bridge();

    // One handler for each event from the page. A second one for the same name replaces the first.
    void on (std::string name, Handler handler);

    // An event to the page. Safe from any thread: it is sent from the main thread.
    void emit (const std::string& name, const cv::Value& payload);

    // An event from the page, as the bound function receives it. Runs the handler on the main
    // thread. A payload that is not JSON, or an event nobody handles, is counted and logged.
    void receive (std::string_view name, std::string_view payloadJson);

    // Until the page is ready, events to it wait; then they all go, in order.
    void pageReady();
    void pageGone();

    std::vector<std::string> unhandledEvents() const;
    bool traceEvents = false; // every event the page sends, to `log`
    std::function<void (const std::string&)> log;

    // The script that delivers one event to the page, as runScript receives it.
    static std::string deliveryScript (const std::string& name, const cv::Value& payload);

private:
    RunScript runScript;
    Post post;
    std::map<std::string, Handler, std::less<>> handlers;

    mutable std::mutex lock;
    bool ready = false;
    std::vector<std::string> waiting;
    std::vector<std::string> unhandled;

    // Cleared when the bridge goes: work that was posted and has not run yet is then dropped.
    // Read and cleared on the main thread only.
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    void send (std::string script);
};

// The script the page runs before anything else: window.__conspire__ with
// backend.emitEvent / addEventListener / removeEventListener and initialisationData. Events go out
// through the function bound under nativeFunctionName.
std::string pageShim (const cv::Value& initialisationData, const std::string& nativeFunctionName);

} // namespace conspire
