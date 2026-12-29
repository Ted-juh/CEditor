#pragma once

// Turtle — a small reader of RDF's Turtle syntax, ours (Modus Operandi plan, step 14). LV2 says
// what a plug-in is in Turtle files (a bundle's manifest.ttl and the data files it points to),
// and the worker reads them with this. It is enough for those files and no more: prefixes and
// the base (both spellings), IRIs and prefixed names, literals (short and long strings, with a
// language or a datatype; numbers; true and false), blank nodes by label and as [ ... ],
// collections ( ... ), `;`, `,` and `a`. What it reads is kept as a flat list of triples with a
// subject index; the queries are what the LV2 reader needs.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace conspire::host::worker::ttl
{

/** A path as UTF-8, which path.string() is not on Windows (it can throw there). */
inline std::string pathText (const std::filesystem::path& p)
{
    const auto u = p.u8string();
    return std::string (u.begin(), u.end());
}

namespace ns
{
    inline constexpr const char* rdf  = "http://www.w3.org/1999/02/22-rdf-syntax-ns#";
    inline constexpr const char* rdfs = "http://www.w3.org/2000/01/rdf-schema#";
    inline constexpr const char* xsd  = "http://www.w3.org/2001/XMLSchema#";
}

struct Node
{
    enum class Kind : unsigned char { none, iri, blank, literal };

    Kind kind = Kind::none;
    std::string value;        // the IRI (resolved), the blank node's label, or the literal's text
    std::string datatype;     // a literal's datatype IRI; empty for a plain string
    std::string language;     // a literal's language tag

    static Node iri (std::string text)   { return { Kind::iri, std::move (text), {}, {} }; }
    static Node blank (std::string text) { return { Kind::blank, std::move (text), {}, {} }; }
    static Node literal (std::string text, std::string type = {}, std::string lang = {})
    {
        return { Kind::literal, std::move (text), std::move (type), std::move (lang) };
    }

    bool isIri() const noexcept     { return kind == Kind::iri; }
    bool isBlank() const noexcept   { return kind == Kind::blank; }
    bool isLiteral() const noexcept { return kind == Kind::literal; }
    bool isValid() const noexcept   { return kind != Kind::none; }
    /** A literal as a number (0 if it is not one). */
    double number() const;
    bool operator== (const Node& other) const noexcept
    {
        return kind == other.kind && value == other.value && datatype == other.datatype && language == other.language;
    }
};

struct Triple
{
    Node subject, predicate, object;
};

class Graph
{
public:
    /** Reads Turtle `text`, resolving relative IRIs against `baseIri`, and adds its triples. On a
        syntax error it adds nothing, returns false and says where in `error`. */
    bool parse (std::string_view text, const std::string& baseIri, std::string& error);
    /** The same for a file; its base is the file's own URI. */
    bool parseFile (const std::filesystem::path& file, std::string& error);

    const std::vector<Triple>& triples() const noexcept { return all; }

    std::vector<Node> objects (const Node& subject, std::string_view predicate) const;
    std::optional<Node> object (const Node& subject, std::string_view predicate) const;
    std::vector<Node> subjects (std::string_view predicate, const Node& object) const;
    bool has (const Node& subject, std::string_view predicate, const Node& object) const;
    /** The members of the collection whose first node is `head` (rdf:first / rdf:rest). */
    std::vector<Node> list (const Node& head) const;

private:
    static std::string keyOf (const Node& node);
    void add (Triple triple);

    std::vector<Triple> all;
    std::unordered_multimap<std::string, std::size_t> bySubject;
    int parses = 0;
};

/** `relative` resolved against `base` (RFC 3986's algorithm, as Turtle files need it). */
std::string resolveIri (const std::string& base, const std::string& relative);

/** A file's URI ("file:///usr/lib/lv2/x.lv2/manifest.ttl"), and back. */
std::string fileUri (const std::filesystem::path& file);
std::optional<std::filesystem::path> pathOfFileUri (const std::string& uri);

} // namespace conspire::host::worker::ttl
