#pragma once

#include "HostTypes.h"

#include <co/Tcp.h>

#include <atomic>
#include <mutex>
#include <deque>
#include <thread>

// ported: the old framework's thread and stream socket are a std::thread and co::TcpServer /
// co::TcpSocket (CE/core/osc), and the queued gestures are cv::Value. The HTTP it speaks is the
// same, byte for byte: one request a connection, answered and closed.

namespace conspire::host
{
// The server thread only reads a published Stage snapshot and queues a short list of gestures.
// Rack edits, plug-in calls and document access remain on the service thread.
class TabletRemote final
{
public:
    TabletRemote() = default;
    ~TabletRemote() {close();}
    TabletRemote(const TabletRemote&) = delete;
    TabletRemote& operator=(const TabletRemote&) = delete;
    bool open(const std::string& address)
    {
        close();
        listener=std::make_unique<co::TcpServer>();
        if(!listener->listen(0,address)) {listener.reset();return false;}
        key=cb::uuidHex();
        addressUrl="http://"+address+":"+std::to_string(listener->boundPort());
        joinUrl=addressUrl+"/#"+key;
        exiting=false;
        worker=std::thread([this]{run();});
        return true;
    }
    void close()
    {
        exiting=true;
        if(listener) listener->close();
        if(worker.joinable()) worker.join();
        listener.reset(); joinUrl.clear(); key.clear(); addressUrl.clear();
        std::scoped_lock lock(mutex);
        pending.clear(); state="{}";
    }
    const std::string& url() const {return joinUrl;}
    void publish(const std::string& json)
    {std::scoped_lock lock(mutex);state=json;}
    std::deque<cv::Value> take()
    {std::scoped_lock lock(mutex);std::deque<cv::Value> out;out.swap(pending);return out;}
private:
    bool threadShouldExit() const {return exiting.load();}
    void run()
    {
        while(!threadShouldExit())
        {
            if(!listener->waitForConnection(100)) {if(!listener->isListening()) return; continue;}
            std::unique_ptr<co::TcpSocket> client(listener->accept());
            if(client) serve(*client);
        }
    }
    void serve(co::TcpSocket& socket)
    {
        std::string data;
        const auto limit=cb::counterMs()+1500;
        std::string request, path, method, token, host, origin;
        int length=0, bodyAt=-1;
        while(!threadShouldExit() && data.size()<8192 && cb::counterMs()<limit)
        {
            if(!socket.waitToRead(80)) continue;
            char buf[1024]; const int n=socket.read(buf,sizeof(buf));
            if(n<=0) return;
            data.append(buf,(size_t)n);
            if(bodyAt<0)
            {
                const std::string& bytes=data;
                const auto end=bytes.find("\r\n\r\n");
                if(end==std::string::npos) continue;
                bodyAt=(int)end+4;
                auto lines=txt::lines(std::string_view(bytes.data(),end));
                const auto first=lines.empty()?StringList{}:txt::tokens(lines[0]," ");
                method=first.size()>0?first[0]:std::string();path=first.size()>1?first[1]:std::string();
                for(const auto& line:lines)
                {
                    const auto field=txt::toLowerCase(txt::upToFirstOccurrenceOf(line,":",false,false));
                    const auto value=txt::trim(txt::fromFirstOccurrenceOf(line,":",false,false));
                    if(field=="host") host=value;
                    if(field=="origin") origin=value;
                    if(field=="x-hostage-session") token=value;
                    if(field=="content-length")
                    {
                        if(!txt::containsOnly(value,"0123456789") || value.size()>4) return;
                        length=txt::intValue(value);
                        if(length>1024) return;
                    }
                }
            }
            if((int)data.size()>=bodyAt+length) break;
        }
        if(threadShouldExit() || bodyAt<0 || (int)data.size()<bodyAt+length) return;
        std::string status="404 Not Found", type="text/plain", body;
        if("http://"+host!=addressUrl || (!origin.empty() && origin!=addressUrl)) status="403 Forbidden";
        else if(method=="GET" && path=="/") {status="200 OK";type="text/html";body=page;}
        else if(token!=key) status="403 Forbidden";
        else if(method=="GET" && path=="/state")
        {std::scoped_lock lock(mutex);body=state;status="200 OK";type="application/json";}
        else if(method=="POST" && path=="/action")
        {
            const auto action=fromJson(std::string_view(data.data()+bodyAt,(size_t)length));
            const auto name=textOf(prop(action,"action"));
            if(name!="next" && name!="previous" && name!="macro") status="400 Bad Request";
            else
            {
                std::scoped_lock lock(mutex);
                if(pending.size()<32) {pending.push_back(action);status="202 Accepted";}
                else status="429 Too Many Requests";
            }
        }
        const std::string response="HTTP/1.1 "+status+"\r\nConnection: close\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'\r\nContent-Type: "+type+"; charset=utf-8\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n"+body;
        const char* bytes=response.data();
        int left=(int)response.size();
        while(left>0 && !threadShouldExit() && socket.waitToWrite(150))
        {
            const auto count=socket.write(bytes,(size_t)std::min(2048,left));
            if(count<=0) break;
            bytes+=count;left-=count;
        }
    }

    std::unique_ptr<co::TcpServer> listener;
    std::string key, addressUrl, joinUrl, state;
    std::mutex mutex;
    std::deque<cv::Value> pending;
    std::atomic<bool> exiting{false};
    std::thread worker;
    static constexpr const char* page=R"HTML(<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>HoSTage remote</title>
<style>html{color-scheme:dark;font:18px system-ui;background:#10161c;color:#edf2f7}main{max-width:45rem;margin:auto;padding:1rem}h1{font-size:clamp(1.8rem,7vw,3.8rem);margin:.3em 0}button,select,input{font:inherit;min-height:2.6rem}button,select{background:#23323d;color:inherit;border:1px solid #537486;border-radius:.35rem;padding:.3rem .7rem}pre{white-space:pre-wrap;font:1.2rem/1.6 monospace}#status,#next{color:#abc0cf}nav,section{display:flex;gap:.6rem;flex-wrap:wrap;align-items:center;margin:.7rem 0}</style>
<main><header>HoSTage</header><p id="status" role="status">Connecting…</p><h1 id="song"></h1><strong id="sectionName"></strong><pre id="chart"></pre><p id="next"></p><nav><button id="prev">Previous song</button><button id="forward">Next song</button></nav><section id="mapping" hidden><label>Macro <select id="mac"></select></label><input id="value" aria-label="Macro value" type="range" min="0" max="100"><button id="tilt" hidden>Use tilt</button></section></main>
<script>
const el=id=>document.getElementById(id);
const key=location.hash.slice(1)||sessionStorage.getItem('hostageKey')||'';
if(location.hash){sessionStorage.setItem('hostageKey',key);history.replaceState(null,'','/')}
const headers={'X-HoSTage-Session':key};let macros=[],drag=false,lastTilt=0;
async function action(name,value){try{const r=await fetch('/action',{method:'POST',headers,body:JSON.stringify({action:name,id:el('mac').value,value})});if(!r.ok)throw Error()}catch{el('status').textContent='Could not send the control.'}}
el('prev').onclick=()=>action('previous');el('forward').onclick=()=>action('next');
el('value').oninput=()=>{drag=true};el('value').onchange=()=>{drag=false;action('macro',Number(el('value').value)/100)};
el('mac').onchange=()=>{el('value').value=(macros.find(m=>m.id===el('mac').value)?.value||0)*100};
if(window.DeviceOrientationEvent && window.isSecureContext){el('tilt').hidden=false;el('tilt').onclick=async()=>{
if(typeof DeviceOrientationEvent.requestPermission==='function' && await DeviceOrientationEvent.requestPermission()!=='granted')return;
const move=e=>{if(typeof e.gamma==='number' && Date.now()-lastTilt>120){lastTilt=Date.now();action('macro',Math.max(0,Math.min(1,(e.gamma+45)/90)))}};
window.addEventListener('deviceorientation',move);el('tilt').textContent='Stop tilt';el('tilt').onclick=()=>location.reload()}}
async function poll(){try{const r=await fetch('/state',{headers,cache:'no-store'});if(!r.ok)throw Error();const s=await r.json();
el('status').textContent=s.tempo?Math.round(s.tempo)+' BPM':'Connected';el('song').textContent=s.song||'No song selected';el('sectionName').textContent=s.section||'';
el('chart').textContent=s.chart||s.notes||'';el('next').textContent=s.next?'Next · '+s.next:'';
el('prev').disabled=!s.previousAvailable;el('forward').disabled=!s.nextAvailable;macros=s.macros||[];el('mapping').style.display=macros.length?'flex':'none';
const list=JSON.stringify(macros.map(m=>[m.id,m.name]));if(el('mac').dataset.list!==list){const old=el('mac').value;el('mac').replaceChildren(...macros.map(m=>new Option(m.name,m.id)));if(macros.some(m=>m.id===old))el('mac').value=old;el('mac').dataset.list=list}if(!drag)el('mac').onchange()
}catch{el('status').textContent='Disconnected. Open the current link from HoSTage.'}setTimeout(poll,400)}poll();
</script></html>)HTML";
};
}
