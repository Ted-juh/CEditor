#pragma once
#include <cm/MidiSystem.h>
#include <cv/Value.h>
#include <filesystem>

namespace conspire::device
{
// All calls and event delivery on the page thread. The MIDI system must outlive us.
class DeviceService
{
public:
    using Emit = std::function<void (const std::string&, const cv::Value&)>;
    DeviceService (cm::MidiSystem&, Emit);
    ~DeviceService();
    static const std::vector<std::string>& events();
    void loadProfiles (const std::filesystem::path&);
    void setUserProfilesFolder (const std::filesystem::path&);
    void addProfile (cv::Value);
    bool handle (std::string_view, const cv::Value&);
    void poll();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
