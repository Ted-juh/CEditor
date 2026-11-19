#pragma once
#include "ShowMedia.h"

namespace ceditor::host::show::gig
{
// A gig is an ordinary portable show. Reading its first record for comparison
// leaves its backing files in the archive and the playing show untouched.
inline juce::var readManifest (const juce::File& file)
{
    juce::FileInputStream input (file);
    if (!input.openedOk()) return {};
    if (media::hasSignature (input))
    {
        const auto line=input.readNextLine();
        return line.endsWithChar(',') ? juce::JSON::parse(line.dropLastCharacters(1)) : juce::var();
    }
    input.setPosition(0);
    return juce::JSON::parse(input.readEntireStreamAsString());
}

inline juce::StringArray changes (const juce::var& oldShow,const juce::var& playing)
{
    juce::StringArray result;
    const auto different=[] (const juce::var& a,const juce::var& b)
    { return juce::JSON::toString(a,true)!=juce::JSON::toString(b,true); };
    auto before=oldShow["rack"].clone(), after=playing["rack"].clone();
    const auto compareRows=[&] (const juce::var& left,const juce::var& right,const char* id,const char* kind)
    {
        std::map<juce::String,juce::var> l,r;
        juce::StringArray oldOrder,newOrder;
        const auto index=[&] (const juce::var& value,auto& rows,auto& order)
        {
            if (const auto* array=value.getArray())
                for (const auto& row:*array)
                {
                    auto key=row[id].toString();
                    rows[key]=row;
                    order.add(key);
                }
        };
        index(left,l,oldOrder);
        index(right,r,newOrder);
        const auto label=[&] (const juce::var& row)
        {
            auto name=row["name"].toString();
            if (name.isEmpty()) name=row["pluginName"].toString();
            if (name.isEmpty()) name=row[id].toString();
            return juce::String(kind)+" · "+name;
        };
        for (const auto& [key,row]:l)
        {
            const auto found=r.find(key);
            if (found==r.end()) result.add(label(row)+" removed");
            else if (different(row,found->second))
            {
                juce::StringArray fields;
                const auto* obj=found->second.getDynamicObject();
                if (obj)
                    for (const auto& field:obj->getProperties())
                        if (different(row[field.name],field.value))
                        {
                            auto name=field.name.toString();
                            if (name=="stateBlob" || name=="stateBlobHash") name="plug-in settings";
                            if (name=="rackRecordId") name="linked rack";
                            fields.addIfNotAlreadyThere(name);
                        }
                result.add(label(found->second)+" changed"+(fields.isEmpty() ? juce::String()
                            : " ("+fields.joinIntoString(", ")+")"));
            }
        }
        for (const auto& [key,row]:r) if (!l.count(key)) result.add(label(row)+" added");
        if (l.size()==r.size() && oldOrder!=newOrder
            && std::all_of(l.begin(),l.end(),[&](const auto& row){return r.count(row.first)!=0;}))
            result.add(juce::String(kind)+" order changed");
    };
    compareRows(before["parts"],after["parts"],"partId","Part");
    compareRows(before["setlist"]["items"],after["setlist"]["items"],"itemId","Song");
    for (auto* rack:{&before,&after})
    {
        if (auto* obj=rack->getDynamicObject())
        {
            obj->removeProperty("parts");
            obj->removeProperty("focusedPartId");
        }
        auto set=(*rack)["setlist"];
        if (auto* obj=set.getDynamicObject()) { obj->removeProperty("items"); obj->removeProperty("currentIndex"); }
    }
    if (auto* obj=after.getDynamicObject())
        for (const auto& field:obj->getProperties())
            if (different(before[field.name],field.value)) result.add("Rack · "+field.name.toString()+" changed");
    for (const auto key:{"library","controller","stagePages","requires"})
        if (different(oldShow[key],playing[key])) result.add(juce::String(key)+" changed");
    return result;
}
}
