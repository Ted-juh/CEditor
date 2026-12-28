// The part of cw::WebView every platform shares (WebViewImpl.h).

#include "WebViewImpl.h"

#include <cv/Json.h>

#include <cstdio>
#include <exception>

namespace cw
{

namespace
{
bool isIdentifier (const std::string& name)
{
    if (name.empty())
        return false;
    for (std::size_t i = 0; i < name.size(); ++i)
    {
        const char c = name[i];
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
        const bool digit = c >= '0' && c <= '9';
        if (! letter && ! (digit && i > 0))
            return false;
    }
    return true;
}

std::string jsonOf (const cv::Value& value)
{
    cv::WriteOptions options;
    options.nonFinite = cv::WriteOptions::NonFinite::null;
    try
    {
        return cv::write (value, options);
    }
    catch (const std::exception&)
    {
        return "null";   // binary data: JSON has no way to hold it
    }
}

std::string bindingScript (const std::string& name)
{
    const auto quoted = jsonOf (cv::Value (name));
    return "window[" + quoted + "]=function(){return window.__cw__.call(" + quoted
           + ",Array.prototype.slice.call(arguments));};";
}
} // namespace

void WebView::Impl::whenReady (std::function<void()> call)
{
    if (ready)
        call();
    else if (created)
        waiting.push_back (std::move (call));
}

void WebView::Impl::becameReady()
{
    if (ready)
        return;
    ready = true;
    auto token = alive;
    auto calls = std::move (waiting);
    waiting.clear();
    for (auto& call : calls)
    {
        call();
        if (! *token)
            return;
    }
    if (options.onReady)
        options.onReady (owner);
}

struct WebView::Reply::State
{
    WebView::Impl* view = nullptr;
    std::shared_ptr<bool> alive;   // the view's lifetime token
    std::int64_t id = 0;
    bool answered = false;

    void answer (bool ok, const std::string& json)
    {
        if (answered || ! *alive || ! view->onOwnerThread())
            return;
        answered = true;
        view->settle (id, ok, json);
    }
};

void WebView::Reply::operator() (const cv::Value& result) const { state->answer (true, jsonOf (result)); }
void WebView::Reply::fail (const std::string& error) const { state->answer (false, jsonOf (cv::Value (error))); }

void WebView::Impl::receive (const std::string& message)
{
    std::int64_t id = 0;
    std::string name;
    cv::Value arguments { cv::Array {} };
    try
    {
        const auto parsed = cv::parse (message);
        if (auto* v = parsed.find ("id"); v != nullptr && v->isNumber())
            id = v->isInt() ? v->asInt() : static_cast<std::int64_t> (v->asDouble());
        if (auto* v = parsed.find ("name"); v != nullptr && v->isString())
            name = v->asString();
        if (auto* v = parsed.find ("args"); v != nullptr && v->isArray())
            arguments = *v;
    }
    catch (const std::exception&)
    {
        return;   // not one of ours
    }

    auto state = std::make_shared<Reply::State>();
    state->view = this;
    state->alive = alive;
    state->id = id;
    Reply reply (state);

    auto found = bindings.find (name);
    if (found == bindings.end())
    {
        reply.fail ("The program has no function called " + name + ".");
        return;
    }
    auto function = found->second;   // the call may unbind it
    try
    {
        function (arguments, reply);
    }
    catch (const std::exception& e)
    {
        reply.fail (e.what());
    }
    catch (...)
    {
        reply.fail ("The program's function failed.");
    }
}

void WebView::Impl::settle (std::int64_t id, bool ok, const std::string& json)
{
    whenReady ([this, id, ok, json]
    {
        run ("window.__cw__&&window.__cw__.settle(" + std::to_string (id) + "," + (ok ? "true" : "false") + "," + json + ");", {});
    });
}

bool WebView::Impl::onOwnerThread() const
{
    if (std::this_thread::get_id() == ownerThread)
        return true;
    static bool said = false;
    if (! said)
    {
        said = true;
        std::fprintf (stderr, "cw::WebView: called from a thread other than the one that made it; the call was dropped.\n");
    }
    return false;
}

std::string WebView::Impl::bootstrapScript (const std::string& post)
{
    return R"JS((function(){
if(window.__cw__)return;
var waiting=new Map(),next=1;
var send=function(text){)JS" + post + R"JS(;};
window.__cw__={
call:function(name,args){
return new Promise(function(resolve,reject){
var id=next++;
waiting.set(id,{resolve:resolve,reject:reject});
try{send(JSON.stringify({id:id,name:name,args:args}));}
catch(e){waiting.delete(id);reject(e);}
});
},
settle:function(id,ok,value){
var w=waiting.get(id);
if(!w)return;
waiting.delete(id);
if(ok)w.resolve(value);else w.reject(new Error(String(value)));
}
};
})();)JS";
}

std::string WebView::Impl::pathUnder (const std::string& home, const std::string& url)
{
    if (url.size() < home.size() || url.compare (0, home.size(), home) != 0)
        return {};
    return "/" + url.substr (home.size());
}

std::string mimeTypeOrDefault (const std::string& mimeType)
{
    return mimeType.empty() ? std::string ("application/octet-stream") : mimeType;
}

// ---------------------------------------------------------------------------------------------

WebView::~WebView() = default;

bool WebView::loadedOK() const { return impl != nullptr && impl->created; }
bool WebView::isReady() const { return impl != nullptr && impl->ready; }
std::string WebView::homeURL() const { return impl != nullptr ? impl->home() : std::string(); }
void* WebView::nativeHandle() const { return impl != nullptr ? impl->handle() : nullptr; }

void WebView::navigate (const std::string& url)
{
    if (impl == nullptr || ! impl->onOwnerThread())
        return;
    std::string target = url;
    if (url.empty() || url == "/")
        target = impl->home();
    else if (url.front() == '/')
        target = impl->home() + url.substr (1);
    impl->whenReady ([i = impl.get(), target] { i->navigateTo (target); });
}

void WebView::setHTML (const std::string& html)
{
    if (impl != nullptr && impl->onOwnerThread())
        impl->whenReady ([i = impl.get(), html] { i->showHTML (html); });
}

void WebView::addInitScript (const std::string& script)
{
    if (impl == nullptr || ! impl->onOwnerThread())
        return;
    impl->whenReady ([i = impl.get(), script]
    {
        i->addScript (script);
        i->run (script, {});
    });
}

bool WebView::bind (const std::string& name, Function function)
{
    if (function == nullptr)
        return false;
    return bindAsync (name, [function = std::move (function)] (const cv::Value& arguments, Reply reply)
    {
        reply (function (arguments));   // a throw is the caller's: it rejects the call
    });
}

bool WebView::bindAsync (const std::string& name, AsyncFunction function)
{
    if (impl == nullptr || ! impl->onOwnerThread() || ! isIdentifier (name) || function == nullptr)
        return false;
    const bool known = impl->bindings.count (name) != 0;
    impl->bindings[name] = std::move (function);
    if (! known)
        addInitScript (bindingScript (name));
    return true;
}

void WebView::unbind (const std::string& name)
{
    if (impl == nullptr || ! impl->onOwnerThread() || impl->bindings.erase (name) == 0)
        return;
    evaluateJavascript ("delete window[" + jsonOf (cv::Value (name)) + "];");
}

bool WebView::evaluateJavascript (const std::string& script, ResultCallback done)
{
    if (impl == nullptr || ! impl->created || ! impl->onOwnerThread())
        return false;
    impl->whenReady ([i = impl.get(), script, done = std::move (done)] { i->run (script, done); });
    return true;
}

void WebView::setZoom (double factor)
{
    if (impl != nullptr && factor > 0 && impl->onOwnerThread())
        impl->whenReady ([i = impl.get(), factor] { i->zoom (factor); });
}

} // namespace cw
