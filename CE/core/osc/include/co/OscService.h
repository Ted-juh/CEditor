// OscService.h — ce.osc's transport (docs/design/ce-osc-module.md): one UDP port to receive on, and
// sending, for one panel.
//
// Packets are read on a thread of their own and queued; the program's main thread takes them off in the
// order they came (through `post`) and hands each on as "oscMessage". A full queue drops the newest and
// counts them. Sending goes out from another thread, in the order sent, so a script never waits on the
// network.
//
// Nothing opens until asked. This computer is free; the network, to listen on or to send to another
// computer, needs the user's yes, asked once per panel and kept on this computer (grantsFile), never in
// the panel file.

#pragma once

#include "co/OscCodec.h"

#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace co
{

class OscService
{
public:
    // Runs `work` on the program's main thread, later. Every callback below is made there.
    using Post = std::function<void (std::function<void()> work)>;

    explicit OscService (Post post);
    ~OscService();

    // Where a received message goes ("oscMessage" { address, args, types, time?, from }).
    std::function<void (const std::string& name, const cv::Value& payload)> emit;

    // Asks the user a yes-or-no question, answered later on the main thread; false when there is
    // nobody to ask. Unset, or false: the answer is no for now, and not remembered.
    std::function<bool (const std::string& question, std::function<void (bool yes)> answer)> ask;

    // Where the answers are kept. Empty: for as long as this service lives.
    std::filesystem::path grantsFile;

    // One ce.osc command: { op, ... }. The ops: listen { port, network, nextFree }, stop, status,
    // target { name, host, port } (no host: forget it), send { to, address, args, types },
    // bundle { to, messages, time }, reset. `panel` names the panel a yes is for.
    cv::Value command (const cv::Value& q);

    // A send the host already has permission for (a configured output). Same ordered sender.
    bool sendToConfiguredOutput (const std::string& host, int port, Bytes packet);

    // The panel went: stop listening, forget the targets and what was counted.
    void reset();

    // Tests: wait until everything queued to send has gone.
    void waitUntilSent (int timeoutMs = 2000);

private:
    struct Receiver;
    struct Sender;
    struct Pending { std::string grantKey; Bytes packet; std::string host; int port = 0; };

    void deliver();
    cv::Value status() const;
    cv::Value refused (const std::string& error, const std::string& why);
    cv::Value listen (int port, bool network, bool nextFree);
    bool openPort (int port, bool network);
    void stopListening();
    cv::Value queueSend (const std::string& host, int port, Bytes packet);
    bool resolve (const cv::Value& to, std::string& host, int& port, std::string& why) const;
    static bool isThisComputer (const std::string& host);

    int granted (const std::string& key) const; // -1 not asked, 0 no, 1 yes
    void remember (const std::string& key, bool yes);
    void askOnce (const std::string& key, const std::string& question);
    void answered (const std::string& key, bool yes);

    Post post;
    std::unique_ptr<Receiver> receiver;
    std::unique_ptr<Sender> sender;
    std::map<std::string, std::pair<std::string, int>> targets; // name -> host, port
    mutable std::map<std::string, bool> grants; // granted() keeps what it reads from the file
    std::map<std::string, bool> asking;
    std::deque<Pending> waitingForYes;
    std::string panelKey { "panel" };
    struct WantedListen { int port = 0; bool nextFree = false; } wantedListen;
    bool waitingToListen = false;
    bool network = false;
    int port = 0;
    long long received = 0, dropped = 0;
    std::string lastError;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace co
