#pragma once
#include "HostTypes.h"
#include <cstring>
#include <fstream>
#include <map>

// ported: the old file included ShowMedia.h for media::hasSignature alone. ShowMedia.h is the
// shows port's and is not ported yet, so its signature is repeated here (show_media_signature,
// below), word for word; when ShowMedia.h lands, include it again and use media::signature.

namespace conspire::host::show::gig
{
/** ShowMedia.h's media::signature: what a portable show with its media starts with. */
inline constexpr char show_media_signature[] = "[\"HoSTage media 1\",\n";

// A gig is an ordinary portable show. Reading its first record for comparison
// leaves its backing files in the archive and the playing show untouched.
inline cv::Value readManifest (const fs::path& file)
{
    std::ifstream input (file, std::ios::binary);
    if (!input.is_open()) return {};
    // ported: media::hasSignature (input), read here (see above)
    char prefix[sizeof (show_media_signature) - 1] = {};
    const bool hasSignature = (bool) input.read (prefix, sizeof (prefix)) && input.gcount() == (std::streamsize) sizeof (prefix)
                         && std::memcmp (prefix, show_media_signature, sizeof (prefix)) == 0;
    if (hasSignature)
    {
        std::string line;
        std::getline (input, line);
        if (! line.empty() && line.back() == '\r') line.pop_back();
        return txt::endsWith (line, ',') ? fromJson (txt::dropLastCharacters (line, 1)) : cv::Value();
    }
    return fromJson (loadFileAsString (file));
}

// Object property order is a serialization detail. Array order is meaningful unless
// a caller explicitly indexes a collection by identity (as for carried library records).
inline bool sameValue (const cv::Value& left, const cv::Value& right)
{
    if (const auto* object = objectOf (left))
    {
        const auto* other = objectOf (right);
        if (other == nullptr || object->size() != other->size())
            return false;
        for (const auto& field : *object)
            if (! hasProp (right, field.first) || ! sameValue (field.second, prop (right, field.first)))
                return false;
        return true;
    }
    if (const auto* values = arrayOf (left))
    {
        if (! right.isArray() || (int) values->size() != sizeOf (right)) return false;
        for (int i = 0; i < (int) values->size(); ++i)
            if (! sameValue ((*values)[(size_t) i], itemOf (right, i))) return false;
        return true;
    }
    if (right.isObject() || right.isArray()) return false;
    if (left.isString() || right.isString())
        return left.isString() && right.isString() && left.asString() == right.asString();
    return toJson (left) == toJson (right);
}

inline StringList changedFields (const cv::Value& before, const cv::Value& after)
{
    StringList fields;
    if (const auto* object = objectOf (before))
        for (const auto& field : *object)
            if (! hasProp (after, field.first)) fields.push_back (field.first);
    if (const auto* object = objectOf (after))
        for (const auto& field : *object)
            if (! hasProp (before, field.first) || ! sameValue (prop (before, field.first), field.second))
                fields.push_back (field.first);
    return fields;
}

inline StringList changes (const cv::Value& oldShow,const cv::Value& playing)
{
    StringList result;
    cv::Value before=prop(oldShow,"rack"), after=prop(playing,"rack");   // ported: copies are deep (was clone())
    const auto compareRows=[&] (const cv::Value& left,const cv::Value& right,const char* id,const char* kind, bool ordered)
    {
        std::map<std::string,cv::Value> l,r;
        StringList oldOrder,newOrder;
        const auto index=[&] (const cv::Value& value,auto& rows,auto& order)
        {
            if (const auto* array=arrayOf(value))
                for (const auto& row:*array)
                {
                    auto key=textOf(prop(row,id));
                    rows[key]=row;
                    order.push_back(key);
                }
        };
        index(left,l,oldOrder);
        index(right,r,newOrder);
        const auto displayName = [&] (const cv::Value& row)
        {
            auto name = textOf (prop (row, "name"));
            if (name.empty()) name = textOf (prop (row, "pluginName"));
            return name.empty() ? textOf (prop (row, id)) : name;
        };
        const auto labels = [&] (const auto& rows, const StringList& order)
        {
            std::map<std::string, int> counts;
            std::map<std::string, std::string> names;
            for (const auto& key : order) ++counts[displayName (rows.at (key))];
            for (int i = 0; i < (int) order.size(); ++i)
            {
                const auto& key = order[(size_t) i];
                const auto name = displayName (rows.at (key));
                auto label = std::string (kind);
                if (counts[name] > 1)
                    label += " " + (ordered ? std::to_string (i + 1) : key);
                names[key] = label + " · " + name;
            }
            return names;
        };
        const auto oldLabels = labels (l, oldOrder);
        const auto newLabels = labels (r, newOrder);
        for (const auto& [key,row]:l)
        {
            const auto found=r.find(key);
            if (found==r.end()) result.push_back (oldLabels.at (key) + " removed");
            else
            {
                const auto changed = changedFields (row, found->second);
                if (changed.empty()) continue;
                StringList fields;
                for (auto name : changed)
                {
                    if (name == "stateBlob" || name == "stateBlobHash") name = "plug-in settings";
                    if (name == "rackRecordId") name = "linked rack";
                    txt::addIfNotAlreadyThere (fields, name);
                }
                result.push_back (newLabels.at (key) + " changed (" + txt::join (fields, ", ") + ")");
            }
        }
        for (const auto& [key,row]:r) if (!l.count(key)) result.push_back (newLabels.at (key) + " added");
        if (ordered)
        {
            StringList oldCommon, newCommon;
            for (const auto& key : oldOrder) if (r.count (key)) oldCommon.push_back (key);
            for (const auto& key : newOrder) if (l.count (key)) newCommon.push_back (key);
            if (oldCommon != newCommon) result.push_back (std::string (kind) + " order changed");
        }
    };
    compareRows(prop(before,"parts"),prop(after,"parts"),"partId","Part", true);
    compareRows(prop(prop(before,"setlist"),"items"),prop(prop(after,"setlist"),"items"),"itemId","Song", true);
    for (auto* rack:{&before,&after})
    {
        if (auto* obj=objectOf(*rack))
        {
            obj->remove("parts");
            obj->remove("focusedPartId");
            // ported: the old var shared the setlist object, so removing from a copy of it removed
            // from the rack; here the rack's own member is edited in place.
            if (auto* set=obj->find("setlist"))
                if (auto* setObject=objectOf(*set)) { setObject->remove("items"); setObject->remove("currentIndex"); }
        }
    }
    for (const auto& field : changedFields (before, after))
        result.push_back ("Rack · " + field + " changed");

    cv::Value oldLibrary = prop (oldShow, "library"), newLibrary = prop (playing, "library");
    compareRows (prop (oldLibrary, "records"), prop (newLibrary, "records"), "recordId", "Library record", false);
    for (auto* library : { &oldLibrary, &newLibrary })
        if (auto* object = objectOf (*library)) object->remove ("records");
    if (! sameValue (oldLibrary, newLibrary)) result.push_back ("library changed");
    for (const auto key : { "controller", "stagePages", "requires" })
        if (! sameValue (prop (oldShow, key), prop (playing, key))) result.push_back (std::string (key) + " changed");
    return result;
}
}
