#pragma once
#include "PanelHost.h"
#include "deviceprofile/ProfileChecksums.h"
#include <cb/Text.h>
#include "Request.h"

namespace baked
{
struct PresetSlot
{
    int slot, program;
    size_t bankIndex = 0;
    const cv::Value* bank = nullptr;
    bool hasBanks = false;
    std::string name, category;

    PresetSlot (const cv::Value* profile, int index, const cv::Value* incoming = nullptr)
        : slot (index), program (std::min (index, 127))
    {
        auto* model = profile ? profile->find ("presets") : nullptr;
        auto* banks = model ? model->find ("banks") : nullptr;
        if (!banks || !banks->isArray() || index < 0) return;
        hasBanks = !banks->asArray().empty();
        for (size_t i = 0; i < banks->asArray().size(); ++i)
        {
            auto& item = banks->asArray()[i];
            auto start = number (item, "startSlot", -1);
            auto count = number (item, "slotCount");
            auto base = number (item, "programBase");
            if (start < 0 || count <= 0 || start + count > 2147483647.) continue;
            auto offset = index - start;
            if (incoming && (incoming->find ("bankMsb") || incoming->find ("bankLsb")))
            {
                auto matches = [&] (const char* key)
                {
                    return !incoming->find (key) || number (*incoming, key) == number (item, key, -1);
                };
                if (!matches ("bankMsb") || !matches ("bankLsb")) continue;
                offset = index - base;
            }
            if (offset < 0 || offset >= count) continue;
            bank = &item;
            bankIndex = i;
            slot = int (start + offset);
            program = int (std::clamp (base + offset, 0., 127.));
            auto entry = [&] (const char* key) -> std::string
            {
                auto* list = item.find (key);
                if (!list || !list->isArray() || size_t (offset) >= list->asArray().size()) return {};
                auto& value = list->asArray()[size_t (offset)];
                return value.isString() ? value.asString() : "";
            };
            name = entry ("names");
            category = entry ("categories");
            if (category.empty()) category = field (item, "category");
            break;
        }
    }

    std::vector<uint8_t> sysex (const cv::Value& profile, const cv::Value& action) const
    {
        cv::Object variables;
        auto* defaults = profile.find ("variables");
        if (!defaults || !defaults->find ("channel")) variables.set ("channel", 1);
        if (!defaults || !defaults->find ("deviceId")) variables.set ("deviceId", 16);
        variables.set ("slot", std::min (slot, 127));
        variables.set ("program", program);
        variables.set ("bank", int (std::min<size_t> (bankIndex, 127)));
        for (auto key : { "bankMsb", "bankLsb" })
            variables.set (key, bank ? int (std::clamp (number (*bank, key), 0., 127.)) : 0);

        // The request codec validates framing and expands each token to one
        // byte. Reserve the checksum position until its input range is known.
        variables.set ("checksum", 0);
        auto bytes = conspire::device::requestBytes (profile.asObject(), action.asObject(), variables);
        auto* checksum = action.find ("checksum");
        if (!checksum || field (*checksum, "type") == "none") return bytes;
        auto& tokens = action.find ("template")->asArray();
        auto position = [&] (const std::string& marker, size_t fallback)
        {
            size_t found = fallback;
            for (size_t i = 0; i < tokens.size(); ++i)
            {
                if (conspire::txt::trim (tokens[i].asString()) != marker) continue;
                if (marker != "$checksum") return i;
                if (found != fallback) throw std::invalid_argument ("Duplicate preset checksum");
                found = i;
            }
            return found;
        };
        auto at = position ("$checksum", tokens.size());
        if (at == tokens.size()) throw std::invalid_argument ("Missing preset checksum token");
        auto first = position (field (*checksum, "from"), position ("$deviceId", 0) + 1);
        auto last = position (field (*checksum, "to"), at - 1);
        if (first > last || last >= at) throw std::invalid_argument ("Invalid preset checksum range");
        auto sum = conspire::device::checksums::toBytes (field (*checksum, "type"),
                                                        std::span<const uint8_t> (bytes).subspan (first, last - first + 1));
        if (sum.empty()) throw std::invalid_argument ("Unsupported preset checksum");
        bytes.erase (bytes.begin() + at);
        bytes.insert (bytes.begin() + at, sum.begin(), sum.end());
        return bytes;
    }

    cv::Value state (const std::string& role, const std::string& source) const
    {
        cv::Object out;
        out.set ("role", role);
        out.set ("source", source);
        out.set ("slot", slot);
        out.set ("program", program);
        out.set ("name", name);
        out.set ("category", category);
        auto id = bank ? field (*bank, "id") : "";
        auto label = bank ? field (*bank, "label") : "";
        out.set ("bankId", id);
        out.set ("bankLabel", label.empty() ? id : label);
        auto* flag = bank ? bank->find ("writable") : nullptr;
        auto type = bank ? field (*bank, "role") : "";
        out.set ("writable", flag && flag->isBool() ? flag->asBool() : type.empty() || type == "user");
        return out;
    }
};
}
