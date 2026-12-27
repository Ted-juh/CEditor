#include "ParameterModel.h"
#include "HostedParameterGroups.h"
#include <set>

namespace conspire::host
{

namespace
{
juce::String words(const juce::String& name)
{
    juce::String result;
    for (auto ch : name.toLowerCase())
        result += juce::CharacterFunctions::isLetterOrDigit(ch) ? ch : (juce::juce_wchar)' ';
    auto tokens = juce::StringArray::fromTokens(result, " ", {});
    tokens.removeEmptyStrings();
    return tokens.joinIntoString(" ");
}

juce::String aliasName(const juce::String& name)
{
    auto tokens = juce::StringArray::fromTokens(name, " ", {});
    tokens.removeEmptyStrings();
    for (auto& token : tokens)
    {
        if (token == "emphasis" || token == "reso") token = "resonance";
        else if (token == "portamento") token = "glide";
        else if (token == "freq" || token == "frequency") token = "cutoff";
    }
    return tokens.joinIntoString(" ");
}

// Sørensen–Dice over adjacent letters. A close spelling is offered only for review.
double similarity(const juce::String& a, const juce::String& b)
{
    if (a.length() < 3 || b.length() < 3) return 0;
    std::map<juce::String,int> pairs;
    for (int i = 1; i < a.length(); ++i) ++pairs[a.substring(i-1,i+1)];
    int shared = 0;
    for (int i = 1; i < b.length(); ++i)
        if (auto it = pairs.find(b.substring(i-1,i+1)); it != pairs.end() && it->second > 0)
        {
            --it->second;
            ++shared;
        }
    return 2.0 * shared / (a.length()+b.length()-2);
}
}

SwapMatch suggestSwapParameter(const ParameterDescriptor& source,const ParameterInventory& replacement)
{
    const auto name = words(source.name);
    if (name.isEmpty()) return {};
    const auto alias = aliasName(name);
    const auto group = words(source.group);
    SwapMatch best;
    double bestScore = 0;
    bool tied = false;
    for (const auto& candidate : replacement.descriptors)
    {
        const auto other = words(candidate.name);
        if (other.isEmpty()) continue;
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
        if (group.isNotEmpty() && group == words(candidate.group)) score += 0.05;
        if (score > bestScore)
        {
            best = {kind,candidate.definitionId};
            bestScore = score;
            tied = false;
        }
        else if (juce::approximatelyEqual(score,bestScore)) tied = true;
    }
    return tied ? SwapMatch{} : best;
}

ParameterInventory describeParameters (juce::AudioProcessor& processor)
{
    ParameterInventory inventory;

    std::map<const juce::AudioProcessorParameter*, juce::String> groups;
    collectGroups (processor.getParameterTree(), {}, groups);

    std::set<juce::String> seen;
    for (auto* parameter : processor.getParameters())
    {
        ParameterDescriptor d;
        d.index = parameter->getParameterIndex();

        // The plug-in's own ID is the identity that survives sessions and updates; the index
        // is only what this build of this plug-in happens to expose it at. Isolated workers forward the vendor ID through the hosted interface.
        if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (parameter))
            d.definitionId = hosted->getParameterID();
        if (d.definitionId.isEmpty())
            d.definitionId = "#" + juce::String (d.index);

        if (seen.contains (d.definitionId))
        {
            inventory.warnings.add ("duplicate parameter ID \"" + d.definitionId
                                    + "\" — index " + juce::String (d.index)
                                    + " addressed as \"" + d.definitionId + "#" + juce::String (d.index) + "\"");
            d.definitionId += "#" + juce::String (d.index);
        }
        seen.insert (d.definitionId);

        d.name          = parameter->getName (128);
        d.label         = parameter->getLabel();
        d.defaultValue  = parameter->getDefaultValue();
        d.numSteps      = parameter->getNumSteps();
        d.discrete      = parameter->isDiscrete();
        d.boolean       = parameter->isBoolean();
        d.automatable   = parameter->isAutomatable();
        d.metaParameter = parameter->isMetaParameter();

        if (const auto it = groups.find (parameter); it != groups.end())
            d.group = it->second;

        if (const auto* remote = dynamic_cast<const HostedParameterGroup*> (parameter))
            if (const auto path = remote->groupPath(); path.isNotEmpty()) d.group = path;
        inventory.descriptors.add (std::move (d));
    }

    return inventory;
}

juce::Array<ControlPage> generateControlPages (const juce::String& partId,
                                               const juce::String& pluginCeId,
                                               const juce::String& pluginName,
                                               const ParameterInventory& inventory,
                                               int slotsPerPage)
{
    slotsPerPage = juce::jmax (1, slotsPerPage);

    // Candidates in registry order, bucketed by group in first-appearance order. Excluded:
    // non-automatable parameters (meters and read-only displays present themselves this
    // way), meta parameters (a plug-in's own macro layer — controlling the macro's targets
    // through the macro AND directly invites fights), and any id carrying "#" — the
    // fallback and collision cases, whose identity is too weak to put on a control page.
    juce::StringArray groupOrder;
    std::map<juce::String, juce::Array<const ParameterDescriptor*>> byGroup;
    for (const auto& d : inventory.descriptors)
    {
        if (! d.automatable || d.metaParameter || d.name.trim().isEmpty()
            || d.definitionId.containsChar ('#'))
            continue;

        if (! groupOrder.contains (d.group))
            groupOrder.add (d.group);
        byGroup[d.group].add (&d);
    }

    juce::Array<ControlPage> pages;
    for (const auto& group : groupOrder)
    {
        const auto& members = byGroup[group];
        const auto chunks = (members.size() + slotsPerPage - 1) / slotsPerPage;
        for (int chunk = 0; chunk < chunks; ++chunk)
        {
            auto page = ControlPage::create ({}, slotsPerPage);
            const auto base = group.isNotEmpty() ? group
                                                 : (pluginName.isNotEmpty() ? pluginName
                                                                            : juce::String ("Main"));
            page.name = chunks > 1 ? base + " " + juce::String (chunk + 1) : base;
            page.generated = true;
            page.generatedForPartId = partId;

            for (int i = 0; i < slotsPerPage; ++i)
            {
                const auto index = chunk * slotsPerPage + i;
                if (index >= members.size())
                    break;

                ControlBinding binding;
                binding.partId = partId;
                binding.pluginCeId = pluginCeId;
                binding.parameterId = members[index]->definitionId;
                page.slots.getReference (i).binding = std::move (binding);
            }

            pages.add (std::move (page));
        }
    }

    return pages;
}

} // namespace conspire::host
