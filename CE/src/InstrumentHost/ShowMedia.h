#pragma once

#include "HostShow.h"
#include "AtomicFileWrite.h"
#include <juce_cryptography/juce_cryptography.h>
#include <array>
#include <cstring>
#include <vector>

namespace conspire::host::show::media
{
// The portable form is a JSON array: the version tag, the ordinary show, then one array
// per asset containing its metadata and base64 chunks. Fixed chunk sizes let a native
// importer read a whole evening's audio with bounded working memory.
inline constexpr char signature[] = "[\"HoSTage media 1\",\n";
inline constexpr int blockSize = 48 * 1024;

inline bool write (const juce::File& file, const juce::var& document, const juce::Array<juce::File>& assets)
{
    const auto manifest = juce::JSON::toString (document, true);
    if (assets.isEmpty()) return writeTextAtomically (file, manifest);
    if (file.getParentDirectory().createDirectory().failed()) return false;
    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        const auto text = [&out] (const juce::String& string)
        { return out.write (string.toRawUTF8(), string.getNumBytesAsUTF8()); };
        if (! out.openedOk() || ! text (signature) || ! text (manifest) || ! text (",\n")) return false;
        std::array<char, blockSize> data;
        for (const auto& asset : assets)
        {
            juce::FileInputStream input (asset);
            const auto size = input.getTotalLength();
            if (! input.openedOk() || size <= 0) return false;
            juce::var info (new juce::DynamicObject());
            info.getDynamicObject()->setProperty ("asset", asset.getFileName());
            info.getDynamicObject()->setProperty ("bytes", size);
            info.getDynamicObject()->setProperty ("sha256", juce::SHA256 (asset).toHexString());
            if (! text ("[" + juce::JSON::toString (info, true) + ",\n")) return false;
            for (juce::int64 left = size; left > 0;)
            {
                const int count = (int) juce::jmin<juce::int64> (left, blockSize);
                if (input.read (data.data(), count) != count || ! text ("\"")
                    || ! juce::Base64::convertToBase64 (out, data.data(), (size_t) count)) return false;
                left -= count;
                if (! text (left ? "\",\n" : "\"\n")) return false;
            }
            if (! text (asset == assets.getLast() ? "]]\n" : "],\n")) return false;
        }
        out.flush();
        if (out.getStatus().failed()) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

inline bool hasSignature (juce::InputStream& stream)
{
    std::array<char, sizeof (signature)-1> prefix;
    return stream.read (prefix.data(), (int) prefix.size()) == (int) prefix.size()
        && std::memcmp (prefix.data(), signature, prefix.size()) == 0;
}

// The caller consumed the signature. Only names from the validated show are resolved.
// Every asset is staged and verified before any new media is made visible.
inline juce::Result read (juce::InputStream& stream, const juce::File& directory, juce::String& manifest)
{
    const auto invalid = juce::Result::fail ("The show's backing media is incomplete or damaged.");
    auto line = stream.readNextLine();
    if (! line.endsWithChar (',')) return invalid;
    manifest = line.dropLastCharacters (1);
    const auto document = juce::JSON::parse (manifest);
    juce::StringArray wanted;
    Performance rack;
    if (document["format"].toString() != formatName || (int) document["version"] > formatVersion
        || ! Performance::fromVar (document["rack"], rack) || ! backingAssets (document, wanted) || wanted.isEmpty())
        return invalid;
    if (directory.createDirectory().failed()) return juce::Result::fail ("Could not create the backing files folder.");
    std::vector<std::unique_ptr<juce::TemporaryFile>> pending;
    while (! wanted.isEmpty())
    {
        line = stream.readNextLine();
        if (! line.startsWithChar ('[') || ! line.endsWithChar (',')) return invalid;
        const auto info = juce::JSON::parse (line.substring (1, line.length()-1));
        const auto id = info["asset"].toString();
        if (! wanted.contains (id)) return invalid;
        wanted.removeString (id);
        const auto target = directory.getChildFile (id);
        auto temp = std::make_unique<juce::TemporaryFile> (target);
        const juce::int64 size = info["bytes"];
        if (size <= 0) return invalid;
        {
            juce::FileOutputStream out (temp->getFile());
            if (! out.openedOk()) return juce::Result::fail ("Could not stage a backing file.");
            for (auto left = size; left > 0;)
            {
                const int count = (int) juce::jmin<juce::int64> (left, blockSize);
                left -= count;
                const int chars = 4 * ((count + 2) / 3);
                juce::MemoryBlock encoded ((size_t) chars + 1, true);
                if (stream.readByte() != '"' || stream.read (encoded.getData(), chars) != chars
                    || stream.readByte() != '"' || (left && stream.readByte() != ',') || stream.readByte() != '\n')
                    return invalid;
                juce::MemoryOutputStream bytes;
                if (! juce::Base64::convertFromBase64 (bytes, static_cast<const char*> (encoded.getData()))
                    || bytes.getDataSize() != (size_t) count || ! out.write (bytes.getData(), bytes.getDataSize()))
                    return invalid;
            }
            out.flush();
            if (out.getStatus().failed()) return invalid;
        }
        if (stream.readNextLine() != (wanted.isEmpty() ? "]]" : "],")) return invalid;
        if (juce::SHA256 (temp->getFile()).toHexString() != info["sha256"].toString()) return invalid;
        pending.push_back (std::move (temp));
    }
    if (! stream.isExhausted()) return invalid;
    juce::InterProcessLock shared ("HoSTageBackingMedia-" + juce::String::toHexString (directory.getFullPathName().hashCode64()));
    const juce::InterProcessLock::ScopedLockType guard (shared);
    if (! guard.isLocked()) return juce::Result::fail ("Could not open the backing media library.");
    for (const auto& temp : pending)
    {
        const auto& target = temp->getTargetFile();
        if (target.exists() && (! target.existsAsFile() || ! target.hasIdenticalContentTo (temp->getFile())))
            return juce::Result::fail ("A different backing file already uses this identifier.");
    }
    juce::Array<juce::File> created;
    for (const auto& temp : pending)
    {
        if (temp->getTargetFile().existsAsFile()) continue;
        if (! temp->overwriteTargetFileWithTemporary())
        {
            for (const auto& file : created) file.deleteFile();
            return juce::Result::fail ("Could not save a backing file.");
        }
        created.add (temp->getTargetFile());
    }
    return juce::Result::ok();
}
}
