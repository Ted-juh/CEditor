#pragma once
#include <quickjs.h>
#include <cv/Json.h>
#include <cstdio>
#include <string>

namespace baked
{
std::string feedbackSource();

// Per-instance profile, NRPN and split-controller state. Called only from the
// main thread, independently of any panel scripts or open web view.
class ClosedFeedback
{
    JSRuntime* runtime = JS_NewRuntime();
    JSContext* context = runtime ? JS_NewContext (runtime) : nullptr;
    JSValue reader = JS_UNDEFINED;

    void clearError()
    {
        auto exception = JS_GetException (context);
        auto text = JS_ToCString (context, exception);
        if (text) std::fprintf (stderr, "MIDI feedback: %s\n", text);
        JS_FreeCString (context, text);
        JS_FreeValue (context, exception);
    }

public:
    ClosedFeedback (const cv::Value& panel, const cv::Value& devices)
    {
        if (!context) return;
        const auto source = feedbackSource();
        auto factory = JS_Eval (context, source.c_str(), source.size(), "feedback.js", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException (factory)) { clearError(); return; }
        const auto data = cv::write (panel);
        const auto profiles = cv::write (devices);
        JSValue args[] = { JS_ParseJSON (context, data.c_str(), data.size(), "panel"),
                           JS_ParseJSON (context, profiles.c_str(), profiles.size(), "profiles") };
        if (!JS_IsException (args[0]) && !JS_IsException (args[1]))
            reader = JS_Call (context, factory, JS_UNDEFINED, 2, args);
        for (auto arg : args) JS_FreeValue (context, arg);
        JS_FreeValue (context, factory);
        if (!JS_IsFunction (context, reader)) clearError();
    }

    ClosedFeedback (const ClosedFeedback&) = delete;
    ClosedFeedback& operator= (const ClosedFeedback&) = delete;
    ~ClosedFeedback()
    {
        if (context) { JS_FreeValue (context, reader); JS_FreeContext (context); }
        if (runtime) JS_FreeRuntime (runtime);
    }

    cv::Value receive (const std::string& hex)
    {
        if (runtime) JS_UpdateStackTop (runtime);
        if (!context || !JS_IsFunction (context, reader)) return {};
        auto arg = JS_NewStringLen (context, hex.data(), hex.size());
        auto result = JS_Call (context, reader, JS_UNDEFINED, 1, &arg);
        JS_FreeValue (context, arg);
        if (JS_IsException (result)) { clearError(); return {}; }
        auto json = JS_JSONStringify (context, result, JS_UNDEFINED, JS_UNDEFINED);
        JS_FreeValue (context, result);
        if (JS_IsException (json)) { clearError(); return {}; }
        auto text = JS_ToCString (context, json);
        const std::string data = text ? text : "{}";
        JS_FreeCString (context, text);
        JS_FreeValue (context, json);
        return cv::parse (data);
    }
};
}
