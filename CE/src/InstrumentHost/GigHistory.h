#pragma once
#include "ShowMedia.h"

namespace conspire::host::show::gig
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

// Object property order is a serialization detail. Array order is meaningful unless
// a caller explicitly indexes a collection by identity (as for carried library records).
inline bool sameValue (const juce::var& left, const juce::var& right)
{
    if (const auto* object = left.getDynamicObject())
    {
        const auto* other = right.getDynamicObject();
        if (other == nullptr || object->getProperties().size() != other->getProperties().size())
            return false;
        for (const auto& field : object->getProperties())
            if (! right.hasProperty (field.name) || ! sameValue (field.value, right[field.name]))
                return false;
        return true;
    }
    if (const auto* values = left.getArray())
    {
        if (! right.isArray() || values->size() != right.size()) return false;
        for (int i = 0; i < values->size(); ++i)
            if (! sameValue (values->getReference (i), right[i])) return false;
        return true;
    }
    if (right.isObject() || right.isArray()) return false;
    if (left.isString() || right.isString())
        return left.isString() && right.isString() && left.toString() == right.toString();
    return juce::JSON::toString (left, true) == juce::JSON::toString (right, true);
}

inline juce::StringArray changedFields (const juce::var& before, const juce::var& after)
{
    juce::StringArray fields;
    if (const auto* object = before.getDynamicObject())
        for (const auto& field : object->getProperties())
            if (! after.hasProperty (field.name)) fields.add (field.name.toString());
    if (const auto* object = after.getDynamicObject())
        for (const auto& field : object->getProperties())
            if (! before.hasProperty (field.name) || ! sameValue (before[field.name], field.value))
                fields.add (field.name.toString());
    return fields;
}

inline juce::StringArray changes (const juce::var& oldShow,const juce::var& playing)
{
    juce::StringArray result;
    auto before=oldShow["rack"].clone(), after=playing["rack"].clone();
    const auto compareRows=[&] (const juce::var& left,const juce::var& right,const char* id,const char* kind, bool ordered)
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
        const auto displayName = [&] (const juce::var& row)
        {
            auto name = row["name"].toString();
            if (name.isEmpty()) name = row["pluginName"].toString();
            return name.isEmpty() ? row[id].toString() : name;
        };
        const auto labels = [&] (const auto& rows, const juce::StringArray& order)
        {
            std::map<juce::String, int> counts;
            std::map<juce::String, juce::String> names;
            for (const auto& key : order) ++counts[displayName (rows.at (key))];
            for (int i = 0; i < order.size(); ++i)
            {
                const auto& key = order[i];
                const auto name = displayName (rows.at (key));
                auto label = juce::String (kind);
                if (counts[name] > 1)
                    label += " " + (ordered ? juce::String (i + 1) : key);
                names[key] = label + juce::String::fromUTF8 (" · ") + name;
            }
            return names;
        };
        const auto oldLabels = labels (l, oldOrder);
        const auto newLabels = labels (r, newOrder);
        for (const auto& [key,row]:l)
        {
            const auto found=r.find(key);
            if (found==r.end()) result.add (oldLabels.at (key) + " removed");
            else
            {
                const auto changed = changedFields (row, found->second);
                if (changed.isEmpty()) continue;
                juce::StringArray fields;
                for (auto name : changed)
                {
                    if (name == "stateBlob" || name == "stateBlobHash") name = "plug-in settings";
                    if (name == "rackRecordId") name = "linked rack";
                    fields.addIfNotAlreadyThere (name);
                }
                result.add (newLabels.at (key) + " changed (" + fields.joinIntoString (", ") + ")");
            }
        }
        for (const auto& [key,row]:r) if (!l.count(key)) result.add (newLabels.at (key) + " added");
        if (ordered)
        {
            juce::StringArray oldCommon, newCommon;
            for (const auto& key : oldOrder) if (r.count (key)) oldCommon.add (key);
            for (const auto& key : newOrder) if (l.count (key)) newCommon.add (key);
            if (oldCommon != newCommon) result.add (juce::String (kind) + " order changed");
        }
    };
    compareRows(before["parts"],after["parts"],"partId","Part", true);
    compareRows(before["setlist"]["items"],after["setlist"]["items"],"itemId","Song", true);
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
    for (const auto& field : changedFields (before, after))
        result.add (juce::String::fromUTF8 ("Rack · ") + field + " changed");

    auto oldLibrary = oldShow["library"].clone(), newLibrary = playing["library"].clone();
    compareRows (oldLibrary["records"], newLibrary["records"], "recordId", "Library record", false);
    for (auto* library : { &oldLibrary, &newLibrary })
        if (auto* object = library->getDynamicObject()) object->removeProperty ("records");
    if (! sameValue (oldLibrary, newLibrary)) result.add ("library changed");
    for (const auto key : { "controller", "stagePages", "requires" })
        if (! sameValue (oldShow[key], playing[key])) result.add (juce::String (key) + " changed");
    return result;
}
}
