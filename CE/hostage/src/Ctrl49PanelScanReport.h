#pragma once

#include "Ctrl49PanelScan.h"
#include <set>
#include <sstream>

namespace conspire::ctrl49::panelscan
{
enum class CaptureWay { printFull, printPlain, screen, x11, none };

inline const char* captureName (CaptureWay w)
{
    switch (w)
    {
        case CaptureWay::printFull:  return "printwindow";
        case CaptureWay::printPlain: return "printwindow-plain";
        case CaptureWay::screen:     return "screen";
        case CaptureWay::x11:        return "x11";
        case CaptureWay::none:       return "blank";
    }
    return "?";
}

struct Control
{
    Param param;
    double value = 0.0;            // when the scan began
    std::string valueText;
    std::optional<Box> box;
    std::string how = "none";      // finder | diff | none
    std::string why;               // when none: what the diff saw
    Overlay kind = Overlay::knob;
    std::optional<KnobColours> colours;   // a placed knob's cap and pointer, off the picture
    int section = -1, page = -1, knob = -1;
};

struct Result
{
    std::string name, vendor, classId;
    int editorWidth = 0, editorHeight = 0;
    CaptureWay capture = CaptureWay::none;
    bool hasEditor = false, finder = false;
    Grouped grouped;
    std::vector<Control> controls;
    std::vector<std::vector<Page>> pages;   // per section
    Image picture;
    std::string problem;                          // empty when ok
};

inline void finishPages (Result& r)
{
    // A visible module and one on a hidden tab can repaint the same knob. A finder hit
    // names the control directly. Two observations based only on changing pixels cannot.
    std::vector<size_t> located;
    std::set<size_t> ambiguous;
    for (size_t i = 0; i < r.controls.size(); ++i)
    {
        const auto& current = r.controls[i];
        if (!current.box) continue;
        for (auto j : located)
        {
            const auto& other = r.controls[j];
            if (current.how != "diff" && other.how != "diff") continue;
            const auto& a = *current.box;
            const auto& b = *other.box;
            const int w = std::max (0, std::min (a.right(), b.right()) - std::max (a.x, b.x));
            const int h = std::max (0, std::min (a.bottom(), b.bottom()) - std::max (a.y, b.y));
            const auto overlap = static_cast<long long> (w) * h;
            if (overlap * 5 < (a.area() + b.area() - overlap) * 4) continue;
            if (current.how == "diff") ambiguous.insert (i);
            if (other.how == "diff") ambiguous.insert (j);
        }
        located.push_back (i);
    }
    for (auto index : ambiguous)
    {
        auto& control = r.controls[index];
        control.box.reset();
        control.how = "none";
        control.why = "multiple parameters repaint the same control";
    }


    // 3 and 4: overlays and pages.
    std::vector<std::optional<Box>> boxes;
    for (auto& c : r.controls)
    {
        c.kind = overlayFor (c.param, c.box);
        if (c.kind == Overlay::knob && c.box)
            c.colours = knobColours (r.picture, *c.box);
        boxes.push_back (c.box);
    }
    for (size_t s = 0; s < r.grouped.sections.size(); ++s)
    {
        r.pages.push_back (layoutPages (r.grouped.sections[s].members, boxes, r.editorWidth, r.editorHeight));
        for (size_t p = 0; p < r.pages[s].size(); ++p)
            for (size_t k = 0; k < r.pages[s][p].members.size(); ++k)
            {
                auto& c = r.controls[r.pages[s][p].members[k]];
                c.page = (int) p;
                c.knob = (int) k;
            }
    }

}

inline std::string jsonResult (const Result& r, const std::string& pluginFile)
{
    std::ostringstream j;
    j << "{\n  \"format\": 1,\n";
    j << "  \"plugin\": { \"name\": " << jsonString (r.name) << ", \"vendor\": " << jsonString (r.vendor)
      << ", \"classId\": " << jsonString (r.classId) << ", \"file\": " << jsonString (pluginFile) << " },\n";
    j << "  \"editor\": { \"width\": " << r.editorWidth << ", \"height\": " << r.editorHeight
      << ", \"capture\": " << jsonString (r.hasEditor ? captureName (r.capture) : "none")
      << ", \"finder\": " << (r.finder ? "true" : "false") << " },\n";
    j << "  \"grouping\": " << jsonString (groupingName (r.grouped.how)) << ",\n";
    j << "  \"controls\": [\n";
    for (size_t i = 0; i < r.controls.size(); ++i)
    {
        const auto& c = r.controls[i];
        j << "    { \"id\": " << c.param.id << ", \"title\": " << jsonString (c.param.title)
          << ", \"units\": " << jsonString (c.param.units) << ", \"stepCount\": " << c.param.stepCount
          << ", \"section\": " << c.section << ", \"how\": " << jsonString (c.how)
          << ", \"kind\": " << jsonString (overlayName (c.kind));
        if (c.box) j << ", \"box\": " << jsonBox (*c.box);
        if (c.colours) j << ", \"cap\": " << jsonColour (c.colours->cap)
                         << ", \"pointer\": " << jsonColour (c.colours->pointer);
        if (! c.why.empty()) j << ", \"why\": " << jsonString (c.why);
        j << " }" << (i + 1 < r.controls.size() ? "," : "") << "\n";
    }
    j << "  ],\n  \"sections\": [\n";
    for (size_t s = 0; s < r.grouped.sections.size(); ++s)
    {
        j << "    { \"name\": " << jsonString (r.grouped.sections[s].name) << ", \"pages\": [";
        for (size_t p = 0; p < r.pages[s].size(); ++p)
        {
            const auto& page = r.pages[s][p];
            j << (p ? ", " : " ") << "{ ";
            if (page.box) j << "\"box\": " << jsonBox (*page.box) << ", ";
            j << "\"controls\": [";
            for (size_t k = 0; k < page.members.size(); ++k)
                j << (k ? ", " : "") << r.controls[page.members[k]].param.id;
            j << "] }";
        }
        j << " ] }" << (s + 1 < r.grouped.sections.size() ? "," : "") << "\n";
    }
    j << "  ]\n}\n";
    return j.str();
}

}
