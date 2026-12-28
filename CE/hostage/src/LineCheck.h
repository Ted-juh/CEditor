#pragma once
#include <cb/Values.h>
#include "HostTypes.h"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace conspire::host
{
struct LineCheckRow
{
    std::string kind,name,portId,portName;
    int channel=-1,width=1;
    bool mapped=false;
    std::string result="Pending";
    float peak=0;
    bool identified=false;
};

struct LineCheck
{
    std::vector<LineCheckRow> rows;
    int index=0;
    bool active=false, confirmMain=false;

    void addRoute (LineCheckRow row)
    {
        const auto same = [&](const LineCheckRow& other) {
            return row.kind == other.kind && row.name == other.name && row.channel == other.channel
                && row.width == other.width && row.portId == other.portId && row.mapped == other.mapped;
        };
        if (std::none_of (rows.begin(), rows.end(), same)) rows.push_back (std::move (row));
    }

    LineCheckRow* current() { return isPositiveAndBelow(index,(int)rows.size()) ? &rows[(size_t)index] : nullptr; }
    void select(int pos) { index=values::clampTo(0,std::max(0,(int)rows.size()-1),pos);confirmMain=false; }
    void clearResults()
    {
        for (auto& r: rows) {r.result=r.mapped?"Pending":"Not mapped";r.peak=0;r.identified=false;}
        select(0);
    }
    void observeInput(int ch,float peak)
    {
        for (auto& r:rows)
        {
            if (!r.mapped || r.kind!="Input" || ch<r.channel || ch>=r.channel+r.width || r.result=="Skipped") continue;
            r.peak=std::max(r.peak,peak);
            if (peak>=1.0f) r.result="Clip";
            else if (peak>=0.0158f && r.result!="Clip") r.result="OK";
        }
    }
    bool refreshMidiPorts (const std::map<std::string, std::string>& ports)
    {
        bool changed = false;
        for (auto& row : rows)
        {
            if (row.kind != "MIDI") continue;
            const auto port = row.portId.empty() ? ports.end() : ports.find (row.portId);
            const bool available = port != ports.end();
            if (available == row.mapped) continue;
            row.mapped = available;
            if (available) row.portName = port->second;
            row.result = available ? "Pending" : "Not mapped";
            changed = true;
        }
        return changed;
    }
    void observeMidi(const std::string& id,const std::string& name,bool uniqueName)
    {
        for (auto& r:rows)
            if (r.mapped && r.kind=="MIDI" && r.result!="Skipped"
                && (r.portId==id || (uniqueName && r.portName==name))) r.result="OK";
    }
    cv::Value state() const
    {
        cv::Array items;
        int passed=0;
        for (const auto& r:rows)
        {
            items.push_back (cv::Object {
                {"kind",r.kind},{"name",r.name},{"channel",r.channel},{"width",r.width},
                {"status",r.result},{"peak",(double) r.peak},{"identified",r.identified},{"mapped",r.mapped} });
            if (r.result=="OK") ++passed;
        }
        return cv::Object { {"rows",std::move(items)},{"index",index},{"active",active},
                            {"passed",passed},{"confirmMain",confirmMain} };
    }
};
}
