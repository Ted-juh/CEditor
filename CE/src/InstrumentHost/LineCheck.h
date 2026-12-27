#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace conspire::host
{
struct LineCheckRow
{
    juce::String kind,name,portId,portName;
    int channel=-1,width=1;
    bool mapped=false;
    juce::String result="Pending";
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

    LineCheckRow* current() { return juce::isPositiveAndBelow(index,(int)rows.size()) ? &rows[(size_t)index] : nullptr; }
    void select(int pos) { index=juce::jlimit(0,juce::jmax(0,(int)rows.size()-1),pos);confirmMain=false; }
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
            r.peak=juce::jmax(r.peak,peak);
            if (peak>=1.0f) r.result="Clip";
            else if (peak>=0.0158f && r.result!="Clip") r.result="OK";
        }
    }
    bool refreshMidiPorts (const juce::StringPairArray& ports)
    {
        bool changed = false;
        for (auto& row : rows)
        {
            if (row.kind != "MIDI") continue;
            const bool available = row.portId.isNotEmpty() && ports.containsKey (row.portId);
            if (available == row.mapped) continue;
            row.mapped = available;
            if (available) row.portName = ports[row.portId];
            row.result = available ? "Pending" : "Not mapped";
            changed = true;
        }
        return changed;
    }
    void observeMidi(const juce::String& id,const juce::String& name,bool uniqueName)
    {
        for (auto& r:rows)
            if (r.mapped && r.kind=="MIDI" && r.result!="Skipped"
                && (r.portId==id || (uniqueName && r.portName==name))) r.result="OK";
    }
    juce::var state() const
    {
        juce::Array<juce::var> values;
        int passed=0;
        for (const auto& r:rows)
        {
            auto* item=new juce::DynamicObject();
            item->setProperty("kind",r.kind);item->setProperty("name",r.name);
            item->setProperty("channel",r.channel);item->setProperty("width",r.width);
            item->setProperty("status",r.result);item->setProperty("peak",r.peak);
            item->setProperty("identified",r.identified);item->setProperty("mapped",r.mapped);
            if (r.result=="OK") ++passed;
            values.add(juce::var(item));
        }
        auto* root=new juce::DynamicObject();
        root->setProperty("rows",values);root->setProperty("index",index);root->setProperty("active",active);
        root->setProperty("passed",passed);root->setProperty("confirmMain",confirmMain);
        return juce::var(root);
    }
};
}
