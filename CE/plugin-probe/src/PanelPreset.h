#pragma once
#include "PanelHost.h"

namespace baked
{
struct PresetSlot
{
    int slot, program;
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
        for (auto& item : banks->asArray())
        {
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
