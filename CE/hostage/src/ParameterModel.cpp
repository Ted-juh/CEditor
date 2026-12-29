#include "ParameterModel.h"
#include "HostedParameterGroups.h"
#include <map>
#include <set>

namespace conspire::host
{

namespace
{
// ported: the old letter test was Unicode's; ours keeps every character past ASCII as a letter
// (names in other scripts stay words) and lower-cases ASCII.
bool isLetterOrDigit (std::uint32_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

std::string words(const std::string& name)
{
    std::string result;
    for (auto ch : txt::codePoints (txt::toLowerCase (name)))
        txt::appendUtf8 (result, isLetterOrDigit(ch) ? ch : (std::uint32_t)' ');
    auto tokens = txt::tokens(result, " ");
    txt::removeEmptyStrings (tokens);
    return txt::join (tokens, " ");
}

std::string aliasName(const std::string& name)
{
    auto tokens = txt::tokens(name, " ");
    txt::removeEmptyStrings (tokens);
    for (auto& token : tokens)
    {
        if (token == "emphasis" || token == "reso") token = "resonance";
        else if (token == "portamento") token = "glide";
        else if (token == "freq" || token == "frequency") token = "cutoff";
    }
    return txt::join (tokens, " ");
}

// Sørensen–Dice over adjacent letters. A close spelling is offered only for review.
double similarity(const std::string& aText, const std::string& bText)
{
    // ported: counted in characters, as the old strings were.
    const auto a = txt::codePoints (aText), b = txt::codePoints (bText);
    if (a.size() < 3 || b.size() < 3) return 0;
    std::map<std::pair<std::uint32_t,std::uint32_t>,int> pairs;
    for (size_t i = 1; i < a.size(); ++i) ++pairs[{a[i-1],a[i]}];
    int shared = 0;
    for (size_t i = 1; i < b.size(); ++i)
        if (auto it = pairs.find({b[i-1],b[i]}); it != pairs.end() && it->second > 0)
        {
            --it->second;
            ++shared;
        }
    return 2.0 * shared / (double) (a.size()+b.size()-2);
}
}

SwapMatch suggestSwapParameter(const ParameterDescriptor& source,const ParameterInventory& replacement)
{
    const auto name = words(source.name);
    if (name.empty()) return {};
    const auto alias = aliasName(name);
    const auto group = words(source.group);
    SwapMatch best;
    double bestScore = 0;
    bool tied = false;
    for (const auto& candidate : replacement.descriptors)
    {
        const auto other = words(candidate.name);
        if (other.empty()) continue;
        SwapMatchKind kind = SwapMatchKind::exact;
        double score = 3;
        if (other != name)
        {
            if (aliasName(other) == alias) { kind = SwapMatchKind::alias; score = 2; }
            else
            {
                kind = SwapMatchKind::guess;
                score = similarity(name,other);
                if (score < 0.55) continue;
            }
        }
        if (! group.empty() && group == words(candidate.group)) score += 0.05;
        if (score > bestScore)
        {
            best = {kind,candidate.definitionId};
            bestScore = score;
            tied = false;
        }
        else if (approximatelyEqual(score,bestScore)) tied = true;
    }
    return tied ? SwapMatch{} : best;
}

ParameterInventory describeParameters (cr::Processor& processor)
{
    ParameterInventory inventory;

    // ported: the old walk of the processor's parameter tree (collectGroups) is gone with the
    // tree; a parameter's group comes from HostedParameterGroup alone, below.
    auto* owner = dynamic_cast<cr::ParameterOwner*> (&processor);
    if (owner == nullptr)
        return inventory;

    std::set<std::string> seen;
    for (auto* parameter : owner->getParameters())
    {
        // One the plug-in asks hosts not to show is left out of the inventory, and with it out of
        // every list the page shows and every choice it offers (an exported panel marks its
        // 2,080 "CC n channel m" MIDI-mapping parameters so). It stays on the processor.
        if (const auto* hidden = dynamic_cast<const HiddenParameter*> (parameter);
            hidden != nullptr && hidden->isHidden())
            continue;

        ParameterDescriptor d;
        d.index = parameter->getParameterIndex();

        // The plug-in's own ID is the identity that survives sessions and updates; the index
        // is only what this build of this plug-in happens to expose it at. Isolated workers forward the vendor ID through the hosted interface.
        const auto* hosted = dynamic_cast<const HostedParameter*> (parameter);
        if (hosted != nullptr)
            d.definitionId = hosted->getParameterID();
        if (d.definitionId.empty())
            d.definitionId = "#" + std::to_string (d.index);

        if (seen.count (d.definitionId) != 0)
        {
            inventory.warnings.push_back ("duplicate parameter ID \"" + d.definitionId
                                    + "\" — index " + std::to_string (d.index)
                                    + " addressed as \"" + d.definitionId + "#" + std::to_string (d.index) + "\"");
            d.definitionId += "#" + std::to_string (d.index);
        }
        seen.insert (d.definitionId);

        d.name          = parameter->getName (128);
        d.label         = parameter->getLabel();
        d.defaultValue  = parameter->getDefaultValue();
        d.numSteps      = parameter->getNumSteps();
        d.discrete      = parameter->isDiscrete();
        d.boolean       = parameter->isBoolean();
        d.automatable   = hosted == nullptr || hosted->isAutomatable();
        d.metaParameter = hosted != nullptr && hosted->isMetaParameter();

        if (const auto* remote = dynamic_cast<const HostedParameterGroup*> (parameter))
            if (const auto path = remote->groupPath(); ! path.empty()) d.group = path;
        inventory.descriptors.push_back (std::move (d));
    }

    return inventory;
}

std::vector<ControlPage> generateControlPages (const std::string& partId,
                                               const std::string& pluginCeId,
                                               const std::string& pluginName,
                                               const ParameterInventory& inventory,
                                               int slotsPerPage)
{
    slotsPerPage = std::max (1, slotsPerPage);

    // Candidates in registry order, bucketed by group in first-appearance order. Excluded:
    // non-automatable parameters (meters and read-only displays present themselves this
    // way), meta parameters (a plug-in's own macro layer — controlling the macro's targets
    // through the macro AND directly invites fights), and any id carrying "#" — the
    // fallback and collision cases, whose identity is too weak to put on a control page.
    StringList groupOrder;
    std::map<std::string, std::vector<const ParameterDescriptor*>> byGroup;
    for (const auto& d : inventory.descriptors)
    {
        if (! d.automatable || d.metaParameter || txt::trim (d.name).empty()
            || txt::containsChar (d.definitionId, '#'))
            continue;

        if (! txt::contains (groupOrder, d.group))
            groupOrder.push_back (d.group);
        byGroup[d.group].push_back (&d);
    }

    std::vector<ControlPage> pages;
    for (const auto& group : groupOrder)
    {
        const auto& members = byGroup[group];
        const auto chunks = ((int) members.size() + slotsPerPage - 1) / slotsPerPage;
        for (int chunk = 0; chunk < chunks; ++chunk)
        {
            auto page = ControlPage::create ({}, slotsPerPage);
            const auto base = ! group.empty() ? group
                                              : (! pluginName.empty() ? pluginName
                                                                      : std::string ("Main"));
            page.name = chunks > 1 ? base + " " + std::to_string (chunk + 1) : base;
            page.generated = true;
            page.generatedForPartId = partId;

            for (int i = 0; i < slotsPerPage; ++i)
            {
                const auto index = chunk * slotsPerPage + i;
                if (index >= (int) members.size())
                    break;

                ControlBinding binding;
                binding.partId = partId;
                binding.pluginCeId = pluginCeId;
                binding.parameterId = members[(size_t) index]->definitionId;
                page.slots[(size_t) i].binding = std::move (binding);
            }

            pages.push_back (std::move (page));
        }
    }

    return pages;
}

} // namespace conspire::host
