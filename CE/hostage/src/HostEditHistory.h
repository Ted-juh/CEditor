#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace conspire::host
{
// Session-local checkpoints. No files or plug-ins are owned by this container.
struct HostEditHistory
{
    struct Entry { std::string state, label, group; double time = 0; };
    std::vector<Entry> undo, redo;
    std::string expectedModel;
    static constexpr size_t maxEntries = 100;
    static constexpr size_t maxBytes = 64 * 1024 * 1024;

    void clear() { undo.clear(); redo.clear(); expectedModel.clear(); }
    void trim()
    {
        auto bytes = [this] {
            size_t total = 0;
            for (const auto& e : undo) total += e.state.size();
            for (const auto& e : redo) total += e.state.size();
            return total;
        };
        while (undo.size() + redo.size() > maxEntries || bytes() > maxBytes)
        {
            if (! undo.empty()) undo.erase (undo.begin());
            else if (! redo.empty()) redo.erase (redo.begin());
            else break;
        }
    }
    void record (Entry entry)
    {
        const bool branching = ! redo.empty();
        redo.clear();
        if (! branching && ! entry.group.empty() && ! undo.empty() && undo.back().group == entry.group
            && entry.time - undo.back().time < 600.0)
            undo.back().time = entry.time;
        else
            undo.push_back (std::move (entry));
        trim();
    }
};
}
