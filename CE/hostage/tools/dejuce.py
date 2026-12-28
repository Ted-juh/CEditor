#!/usr/bin/env python3
"""dejuce.py — the mechanical first pass of a HoSTage port (CE/hostage/PORTING.md).

    python3 CE/hostage/tools/dejuce.py <in> [<out>]      (no <out>: writes to stdout)

Replaces the old framework's types and free functions by ours where the replacement is one for
one (PORTING.md's type map), and marks with `/*PORT*/` what it saw but cannot rewrite on its own.
It reads our own old code only; it never opens anything of the framework's. What it leaves is
method calls (`.isNotEmpty()`, `.getProperty`, `.add`...): those need a person, because the same
name means different things on different types. Run it once, then port by hand and delete every
`/*PORT*/` mark.
"""
import re, sys

TYPES = [
    (r'juce::StringPairArray\b', 'std::map<std::string, std::string>'),
    (r'juce::StringArray\b', 'std::vector<std::string>'),
    (r'juce::String\b', 'std::string'),
    (r'juce::DynamicObject::Ptr\b', 'cv::Value /*PORT: was DynamicObject::Ptr*/'),
    (r'juce::DynamicObject\b', 'cv::Object'),
    (r'juce::var\b', 'cv::Value'),
    (r'juce::File\b', 'fs::path'),
    (r'juce::SortedSet\s*<', 'std::set<'),
    (r'juce::Array\s*<', 'std::vector<'),
    (r'juce::OwnedArray\s*<\s*([\w:]+)\s*>', r'std::vector<std::unique_ptr<\1>>'),
    (r'juce::int64\b', 'std::int64_t'), (r'juce::uint64\b', 'std::uint64_t'),
    (r'juce::int32\b', 'std::int32_t'), (r'juce::uint32\b', 'std::uint32_t'),
    (r'juce::int16\b', 'std::int16_t'), (r'juce::uint16\b', 'std::uint16_t'),
    (r'juce::int8\b', 'std::int8_t'),   (r'juce::uint8\b', 'std::uint8_t'),
    (r'juce::juce_wchar\b', 'std::uint32_t'),
    (r'juce::MidiMessage\b', 'cm::MidiMessage'),
    (r'juce::MidiBuffer\b', 'cm::MidiBuffer'),
    (r'juce::MemoryBlock\b', 'std::vector<std::uint8_t>'),
    (r'juce::Result\b', 'cb::Result'),
    (r'juce::Uuid\(\)\.toDashedString\(\)', 'cb::uuid()'),
    (r'juce::Uuid\(\)\.toString\(\)', 'cb::uuidHex()'),
    (r'juce::Time::getMillisecondCounterHiRes\(\)', 'cb::counterMs()'),
    (r'juce::Time::getMillisecondCounter\(\)', 'cb::counterMs32()'),
    (r'juce::Time::currentTimeMillis\(\)', 'cb::nowMs()'),
    (r'juce::jlimit\b', 'clampTo'),
    (r'juce::jmax\b', 'std::max'), (r'juce::jmin\b', 'std::min'),
    (r'juce::roundToInt\b', 'roundToInt'),
    (r'juce::isPositiveAndBelow\b', 'isPositiveAndBelow'),
    (r'juce::approximatelyEqual\b', 'approximatelyEqual'),
    (r'juce::ignoreUnused\b', 'unused'),
    (r'juce::ScopedValueSetter\b', 'ScopedValueSetter'),
    (r'juce::ScopeGuard\b', 'ScopeGuard'),
    (r'juce::JSON::parse\b', 'fromJson'),
    (r'juce::JSON::toString\b', 'toJson'),
    (r'juce::MathConstants<(float|double)>::pi\b', r'std::numbers::pi_v<\1>'),
    (r'juce::MathConstants<(float|double)>::twoPi\b', r'(2 * std::numbers::pi_v<\1>)'),
    (r'\bjassert\b', 'assert'),
    (r'\bjassertfalse\b', 'assert (false)'),
    (r'juce::MidiInput\b', 'cm::MidiSystem::Input'),
    (r'juce::MidiOutput\b', 'cm::MidiSystem::Output'),
    (r'juce::MidiDeviceInfo\b', 'cm::LivePort'),
    (r'juce::AudioProcessor\b', 'cr::Processor'),
]
METHODS = [
    (r'\.toStdString\(\)', ''),
    (r'\.isEmpty\(\)', '.empty()'),
    (r'\b([A-Za-z_][\w.]*(?:->[\w]+)*)\.isNotEmpty\(\)', r'! \1.empty()'),
    (r'\.getFullPathName\(\)', '.string()  /*PORT: utf8? cb::utf8FromPath*/'),
    (r'\.getChildFile\s*\(', ' / ('),
    (r'\.getFileName\(\)', '.filename().string()'),
    (r'\.getReference\s*\(([^()]*)\)', r'[\1]'),
    (r'\.clearQuick\(\)', '.clear()'),
]

def convert(text, methods=True):
    for pat, rep in TYPES:
        text = re.sub(pat, rep, text)
    if methods:
        for pat, rep in METHODS:
            text = re.sub(pat, rep, text)
    # Whatever is still the framework's gets a mark, once per line.
    out = []
    for line in text.split('\n'):
        if re.search(r'\bjuce::|JUCE_|<juce_', line) and '/*PORT*/' not in line:
            line += ' /*PORT*/'
        out.append(line)
    return '\n'.join(out)

if __name__ == '__main__':
    src = open(sys.argv[1], encoding='utf-8').read()
    result = convert(src, methods='--types-only' not in sys.argv)
    args = [a for a in sys.argv[2:] if not a.startswith('--')]
    if args:
        open(args[0], 'w', encoding='utf-8').write(result)
    else:
        sys.stdout.write(result)
