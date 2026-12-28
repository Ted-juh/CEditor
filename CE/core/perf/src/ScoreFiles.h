// ScoreFiles.h — what the practice score reader needs to open MusicXML (private to cp_perf).
//
// ported: the reader used the old framework's XML document, zip file and text decoding. These are
// ours, small, for what a score needs:
//
//   XmlElement, parseXml   a document tree: elements, attributes in order, text. Comments,
//                          processing instructions and the DOCTYPE are skipped; the five named
//                          entities and numeric character references are decoded; text that is
//                          only whitespace is dropped.
//   ZipReader              the central directory of a zip, and an entry's bytes, stored or
//                          deflated (RFC 1951, our own inflater). No zip64, no encryption.
//   textFromBytes          bytes to UTF-8: a UTF-8 byte order mark dropped, UTF-16 (with its
//                          mark) converted.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace conspire::practice::files
{

class XmlElement
{
public:
    explicit XmlElement (std::string tagName = {}) : tag (std::move (tagName)) {}
    XmlElement (const XmlElement& other);
    XmlElement& operator= (const XmlElement&) = delete;

    const std::string& getTagName() const noexcept { return tag; }
    bool hasTagName (std::string_view name) const noexcept { return tag == name; }
    bool isTextElement() const noexcept { return tag.empty(); }

    XmlElement* getChildByName (std::string_view name) const noexcept;
    /** The text of this element and everything inside it, in document order. */
    std::string getAllSubText() const;

    int getNumAttributes() const noexcept { return (int) attributes.size(); }
    const std::string& getAttributeName (int i) const { return attributes[(size_t) i].first; }
    const std::string& getAttributeValue (int i) const { return attributes[(size_t) i].second; }
    bool hasAttribute (std::string_view name) const noexcept { return find (name) != nullptr; }
    std::string getStringAttribute (std::string_view name, const std::string& fallback = {}) const;
    double getDoubleAttribute (std::string_view name, double fallback = 0.0) const;
    int getIntAttribute (std::string_view name, int fallback = 0) const;
    /** True when the value starts with 1, t or y (any case). */
    bool getBoolAttribute (std::string_view name, bool fallback = false) const;
    void setAttribute (const std::string& name, const std::string& value);

    void addChildElement (XmlElement* child) { if (child != nullptr) children.emplace_back (child); }
    XmlElement* createNewChildElement (const std::string& name)
    {
        children.push_back (std::make_unique<XmlElement> (name));
        return children.back().get();
    }
    void addText (std::string content)
    {
        auto node = std::make_unique<XmlElement>();
        node->text = std::move (content);
        children.push_back (std::move (node));
    }

    /** Child elements (text is skipped), all of them or those with one name. */
    class ChildIterator
    {
    public:
        using List = std::vector<std::unique_ptr<XmlElement>>;
        ChildIterator (const List& list, std::size_t at, std::string_view name) : items (&list), index (at), wanted (name) { skip(); }
        XmlElement* operator*() const noexcept { return (*items)[index].get(); }
        ChildIterator& operator++() { ++index; skip(); return *this; }
        bool operator!= (const ChildIterator& other) const noexcept { return index != other.index; }
        ChildIterator begin() const { return *this; }
        ChildIterator end() const { return ChildIterator (*items, items->size(), wanted); }
    private:
        void skip()
        {
            while (index < items->size() && ((*items)[index]->isTextElement() || (! wanted.empty() && ! (*items)[index]->hasTagName (wanted))))
                ++index;
        }
        const List* items;
        std::size_t index;
        std::string wanted;
    };
    ChildIterator getChildIterator() const { return ChildIterator (children, 0, {}); }
    ChildIterator getChildWithTagNameIterator (std::string_view name) const { return ChildIterator (children, 0, name); }

private:
    const std::string* find (std::string_view name) const noexcept;

    std::string tag, text;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<std::unique_ptr<XmlElement>> children;
};

/** The document's root element, or null for text that is not well-formed XML. */
std::unique_ptr<XmlElement> parseXml (std::string_view text);

std::string textFromBytes (const std::uint8_t* data, std::size_t size);

class ZipReader
{
public:
    struct Entry
    {
        std::string filename;
        std::int64_t uncompressedSize = 0, compressedSize = 0;
        int method = 0;
        std::size_t localHeaderOffset = 0;
    };

    /** False when the bytes are not a zip this reader understands. The bytes must outlive it. */
    bool open (const std::uint8_t* data, std::size_t size);
    const Entry* getEntry (std::string_view name) const noexcept;
    /** The entry's bytes; nothing when they cannot be read or do not come to its size. */
    std::optional<std::vector<std::uint8_t>> read (const Entry& entry) const;

private:
    const std::uint8_t* bytes = nullptr;
    std::size_t length = 0;
    std::vector<Entry> entries;
};

/** Raw DEFLATE (RFC 1951) into `out`, at most `limit` bytes. False for a damaged stream. */
bool inflate (const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& out, std::size_t limit);

} // namespace conspire::practice::files
