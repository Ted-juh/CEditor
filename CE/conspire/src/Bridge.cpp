#include "Bridge.h"

#include "cv/Json.h"

namespace conspire
{

Bridge::Bridge (RunScript runScriptIn, Post postIn) : runScript (std::move (runScriptIn)), post (std::move (postIn))
{
    if (! post)
        post = [] (std::function<void()> work) { work(); };
}

Bridge::~Bridge()
{
    *alive = false;
}

void Bridge::on (std::string name, Handler handler)
{
    handlers[std::move (name)] = std::move (handler);
}

std::string Bridge::deliveryScript (const std::string& name, const cv::Value& payload)
{
    // The payload goes as a JSON text inside a string, and the page parses it: one escape, done by
    // our writer, so nothing the payload holds can end the script early. Infinity and NaN go as
    // null, as JSON.stringify sends them the other way.
    cv::WriteOptions options;
    options.nonFinite = cv::WriteOptions::NonFinite::null;
    const auto json = cv::write (payload, options);
    return "window.__conspire__&&window.__conspire__._deliver(" + cv::write (cv::Value (name)) + ","
           + cv::write (cv::Value (json)) + ");";
}

void Bridge::emit (const std::string& name, const cv::Value& payload)
{
    send (deliveryScript (name, payload));
}

void Bridge::send (std::string script)
{
    post ([this, token = alive, script = std::move (script)]() mutable
    {
        if (! *token)
            return;   // the bridge went while this waited its turn
        {
            std::lock_guard<std::mutex> l (lock);
            if (! ready)
            {
                waiting.push_back (std::move (script));
                return;
            }
        }
        runScript (script);
    });
}

void Bridge::pageReady()
{
    std::vector<std::string> toSend;
    {
        std::lock_guard<std::mutex> l (lock);
        ready = true;
        toSend.swap (waiting);
    }
    for (auto& script : toSend)
        runScript (script);
}

void Bridge::pageGone()
{
    std::lock_guard<std::mutex> l (lock);
    ready = false;
}

void Bridge::receive (std::string_view name, std::string_view payloadJson)
{
    cv::Value payload;
    try
    {
        payload = payloadJson.empty() ? cv::Value() : cv::parse (payloadJson);
    }
    catch (const std::exception& e)
    {
        if (log) log ("event " + std::string (name) + ": the payload is not JSON: " + e.what());
        return;
    }

    post ([this, token = alive, name = std::string (name), payload = std::move (payload)]
    {
        if (! *token)
            return;   // the bridge went while this waited its turn
        if (auto found = handlers.find (name); found != handlers.end())
        {
            if (traceEvents && log) log ("event " + name);
            try
            {
                found->second (payload);
            }
            catch (const std::exception& e)
            {
                if (log) log ("event " + name + " failed: " + e.what());
            }
            return;
        }

        {
            std::lock_guard<std::mutex> l (lock);
            unhandled.push_back (name);
        }
        if (log) log ("no handler yet for the event " + name);
    });
}

std::vector<std::string> Bridge::unhandledEvents() const
{
    std::lock_guard<std::mutex> l (lock);
    return unhandled;
}

std::string pageShim (const cv::Value& initialisationData, const std::string& nativeFunctionName)
{
    return R"JS((function () {
  if (window.__conspire__) return;
  var listeners = new Map();
  var nextToken = 1;
  var send = function (name, json) {
    var native = window[)JS" + cv::write (cv::Value (nativeFunctionName)) + R"JS(];
    if (typeof native === 'function') native(name, json);
    else console.error('[conspire] the program is not listening yet; dropped ' + name);
  };
  window.__conspire__ = {
    initialisationData: )JS" + cv::write (initialisationData) + R"JS(,
    backend: {
      emitEvent: function (name, payload) {
        send(String(name), JSON.stringify(payload === undefined ? null : payload));
      },
      addEventListener: function (name, callback) {
        var token = nextToken++;
        listeners.set(token, { name: String(name), callback: callback });
        return token;
      },
      removeEventListener: function (token) { listeners.delete(token); }
    },
    _deliver: function (name, json) {
      var payload = JSON.parse(json);
      Array.from(listeners.values()).forEach(function (l) {
        if (l.name !== name) return;
        try { l.callback(payload); } catch (e) { console.error('[conspire] listener for ' + name + ' failed', e); }
      });
    }
  };
})();)JS";
}

} // namespace conspire
