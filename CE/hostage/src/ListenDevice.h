#pragma once
#include <map>
#include <memory>
#include <string>

namespace conspire::host
{
// The audio graph produces stereo at the Main device's rate. The standalone
// backend delivers it to an explicitly selected, independently clocked device.
struct ListenDevice
{
    virtual ~ListenDevice() = default;
    virtual std::map<std::string,std::string> outputs() = 0;
    virtual bool select(const std::string& name, int rate) = 0;
    virtual void write(const float* left,const float* right,int frames,int rate) noexcept = 0;
};
std::shared_ptr<ListenDevice> makePipeWireListen();
}
