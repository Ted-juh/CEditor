// Turtle.cpp — the Turtle reader (Turtle.h says what it reads). A recursive descent over the
// text, after the grammar of the W3C's Turtle recommendation (2014), written for the LV2 host.

#include "Turtle.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

namespace conspire::host::worker::ttl
{

double Node::number() const
{
    if (kind != Kind::literal) return 0.0;
    if (value == "true") return 1.0;
    if (value == "false") return 0.0;
    return std::strtod (value.c_str(), nullptr);
}

// -- IRIs ----------------------------------------------------------------------------------------

namespace
{
struct IriParts
{
    std::string scheme, authority, path, query, fragment;
    bool hasAuthority = false, hasQuery = false, hasFragment = false;
};

IriParts split (const std::string& iri)
{
    IriParts p;
    std::size_t at = 0;
    const auto colon = iri.find (':');
    if (colon != std::string::npos && colon > 0 && std::isalpha ((unsigned char) iri[0]))
    {
        bool schemeChars = true;
        for (std::size_t i = 0; i < colon; ++i)
        {
            const auto c = (unsigned char) iri[i];
            if (! (std::isalnum (c) || c == '+' || c == '-' || c == '.')) { schemeChars = false; break; }
        }
        if (schemeChars) { p.scheme = iri.substr (0, colon); at = colon + 1; }
    }
    if (iri.compare (at, 2, "//") == 0)
    {
        p.hasAuthority = true;
        const auto end = iri.find_first_of ("/?#", at + 2);
        p.authority = iri.substr (at + 2, end == std::string::npos ? std::string::npos : end - at - 2);
        at = end == std::string::npos ? iri.size() : end;
    }
    const auto pathEnd = iri.find_first_of ("?#", at);
    p.path = iri.substr (at, pathEnd == std::string::npos ? std::string::npos : pathEnd - at);
    at = pathEnd == std::string::npos ? iri.size() : pathEnd;
    if (at < iri.size() && iri[at] == '?')
    {
        p.hasQuery = true;
        const auto end = iri.find ('#', at);
        p.query = iri.substr (at + 1, end == std::string::npos ? std::string::npos : end - at - 1);
        at = end == std::string::npos ? iri.size() : end;
    }
    if (at < iri.size() && iri[at] == '#')
    {
        p.hasFragment = true;
        p.fragment = iri.substr (at + 1);
    }
    return p;
}

/** RFC 3986, 5.2.4: "a/b/../c/./d" is "a/c/d". */
std::string removeDotSegments (std::string input)
{
    std::string output;
    while (! input.empty())
    {
        if (input.compare (0, 3, "../") == 0) input.erase (0, 3);
        else if (input.compare (0, 2, "./") == 0) input.erase (0, 2);
        else if (input.compare (0, 3, "/./") == 0) input.erase (0, 2);
        else if (input == "/.") input = "/";
        else if (input.compare (0, 4, "/../") == 0 || input == "/..")
        {
            input = input.size() == 3 ? std::string ("/") : input.substr (3);
            const auto slash = output.rfind ('/');
            output.erase (slash == std::string::npos ? 0 : slash);
        }
        else if (input == "." || input == "..") input.clear();
        else
        {
            const auto next = input.find ('/', input[0] == '/' ? 1 : 0);
            output += input.substr (0, next);
            input.erase (0, next == std::string::npos ? input.size() : next);
        }
    }
    return output;
}

std::string join (const IriParts& p)
{
    std::string out;
    if (! p.scheme.empty()) out += p.scheme + ":";
    if (p.hasAuthority) out += "//" + p.authority;
    out += p.path;
    if (p.hasQuery) out += "?" + p.query;
    if (p.hasFragment) out += "#" + p.fragment;
    return out;
}
} // namespace

std::string resolveIri (const std::string& base, const std::string& relative)
{
    const auto r = split (relative);
    if (! r.scheme.empty())
    {
        auto t = r;
        t.path = removeDotSegments (r.path);
        return join (t);
    }
    const auto b = split (base);
    IriParts t;
    t.scheme = b.scheme;
    if (r.hasAuthority)
    {
        t.hasAuthority = true;
        t.authority = r.authority;
        t.path = removeDotSegments (r.path);
        t.hasQuery = r.hasQuery;
        t.query = r.query;
    }
    else
    {
        t.hasAuthority = b.hasAuthority;
        t.authority = b.authority;
        if (r.path.empty())
        {
            t.path = b.path;
            t.hasQuery = r.hasQuery || b.hasQuery;
            t.query = r.hasQuery ? r.query : b.query;
        }
        else
        {
            if (r.path[0] == '/')
                t.path = removeDotSegments (r.path);
            else
            {
                std::string merged;
                if (b.hasAuthority && b.path.empty())
                    merged = "/" + r.path;
                else
                {
                    const auto slash = b.path.rfind ('/');
                    merged = (slash == std::string::npos ? std::string() : b.path.substr (0, slash + 1)) + r.path;
                }
                t.path = removeDotSegments (merged);
            }
            t.hasQuery = r.hasQuery;
            t.query = r.query;
        }
    }
    t.hasFragment = r.hasFragment;
    t.fragment = r.fragment;
    return join (t);
}

std::string fileUri (const std::filesystem::path& file)
{
    const auto text = std::filesystem::absolute (file).generic_u8string();
    const std::string path (reinterpret_cast<const char*> (text.data()), text.size());
    std::string out = "file://";
    if (path.empty() || path[0] != '/') out += '/';   // "C:/..." on Windows
    static const char* const hex = "0123456789ABCDEF";
    for (const auto ch : path)
    {
        const auto c = (unsigned char) ch;
        if (std::isalnum (c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':'
            || c == '+' || c == ',' || c == '=' || c == '@' || c == '!' || c == '$' || c == '&' || c == '\'')
            out += (char) c;
        else
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::optional<std::filesystem::path> pathOfFileUri (const std::string& uri)
{
    if (uri.compare (0, 7, "file://") != 0) return std::nullopt;
    auto rest = uri.substr (7);
    if (rest.compare (0, 9, "localhost") == 0) rest.erase (0, 9);
    const auto cut = rest.find_first_of ("?#");
    if (cut != std::string::npos) rest.erase (cut);
    std::string decoded;
    for (std::size_t i = 0; i < rest.size(); ++i)
    {
        if (rest[i] == '%' && i + 2 < rest.size() && std::isxdigit ((unsigned char) rest[i + 1])
            && std::isxdigit ((unsigned char) rest[i + 2]))
        {
            decoded += (char) std::strtol (rest.substr (i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        }
        else
            decoded += rest[i];
    }
   #if defined (_WIN32)
    if (decoded.size() > 2 && decoded[0] == '/' && decoded[2] == ':') decoded.erase (0, 1);
   #endif
    return std::filesystem::path (std::u8string (reinterpret_cast<const char8_t*> (decoded.data()), decoded.size()));
}

// -- The parser ----------------------------------------------------------------------------------

namespace
{
struct SyntaxError
{
    std::string message;
};

class Parser
{
public:
    Parser (std::string_view textToRead, std::string baseToUse, int parseNumber, std::vector<Triple>& out)
        : text (textToRead), base (std::move (baseToUse)), blankPrefix ("b" + std::to_string (parseNumber) + "_"), triples (out) {}

    void run()
    {
        // A byte order mark is not Turtle, but editors write one.
        if (text.substr (0, 3) == "\xEF\xBB\xBF") at = 3;
        for (skip(); at < text.size(); skip())
            statement();
    }

    std::size_t line() const
    {
        std::size_t n = 1;
        for (std::size_t i = 0; i < at && i < text.size(); ++i)
            if (text[i] == '\n') ++n;
        return n;
    }

private:
    [[noreturn]] void fail (const std::string& what) const { throw SyntaxError { what }; }

    char peek (std::size_t ahead = 0) const { return at + ahead < text.size() ? text[at + ahead] : '\0'; }

    void skip()
    {
        while (at < text.size())
        {
            const auto c = text[at];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++at;
            else if (c == '#') { while (at < text.size() && text[at] != '\n') ++at; }
            else break;
        }
    }

    void expect (char c)
    {
        skip();
        if (peek() != c) fail (std::string ("expected '") + c + "'");
        ++at;
    }

    bool keyword (std::string_view word, bool caseInsensitive)
    {
        if (at + word.size() > text.size()) return false;
        for (std::size_t i = 0; i < word.size(); ++i)
        {
            const auto a = text[at + i], b = word[i];
            if (caseInsensitive ? std::tolower ((unsigned char) a) != std::tolower ((unsigned char) b) : a != b) return false;
        }
        const auto after = peek (word.size());
        if (isNameChar (after) || after == ':') return false;
        at += word.size();
        return true;
    }

    static bool isNameChar (char c)
    {
        const auto u = (unsigned char) c;
        return std::isalnum (u) || c == '_' || c == '-' || u >= 0x80;
    }

    void statement()
    {
        if (peek() == '@')
        {
            ++at;
            if (keyword ("prefix", false)) { prefixDirective(); expect ('.'); return; }
            if (keyword ("base", false)) { baseDirective(); expect ('.'); return; }
            fail ("unknown directive");
        }
        if (keyword ("PREFIX", true)) { prefixDirective(); return; }
        if (keyword ("BASE", true)) { baseDirective(); return; }

        if (peek() == '[')
        {
            const auto subject = blankNodePropertyList();
            skip();
            if (peek() != '.') predicateObjectList (subject);
        }
        else
            predicateObjectList (subjectNode());
        expect ('.');
    }

    void prefixDirective()
    {
        skip();
        std::string name;
        while (at < text.size() && text[at] != ':')
        {
            if (! (isNameChar (text[at]) || text[at] == '.')) fail ("bad prefix name");
            name += text[at++];
        }
        if (peek() != ':') fail ("expected ':' after the prefix name");
        ++at;
        skip();
        prefixes[name] = iriRef();
    }

    void baseDirective()
    {
        skip();
        base = iriRef();
    }

    Node subjectNode()
    {
        skip();
        const auto c = peek();
        if (c == '<') return Node::iri (iriRef());
        if (c == '_' && peek (1) == ':') return blankLabel();
        if (c == '(') return collection();
        return Node::iri (prefixedName());
    }

    void predicateObjectList (const Node& subject)
    {
        for (;;)
        {
            skip();
            const auto predicate = verb();
            objectList (subject, predicate);
            skip();
            if (peek() != ';') return;
            while (peek() == ';') { ++at; skip(); }
            // A trailing ';' before '.' or ']' is allowed.
            if (peek() == '.' || peek() == ']' || at >= text.size()) return;
        }
    }

    Node verb()
    {
        skip();
        if (peek() == 'a')
        {
            const auto after = peek (1);
            if (! isNameChar (after) && after != ':' && after != '.')
            {
                ++at;
                return Node::iri (std::string (ns::rdf) + "type");
            }
        }
        if (peek() == '<') return Node::iri (iriRef());
        return Node::iri (prefixedName());
    }

    void objectList (const Node& subject, const Node& predicate)
    {
        for (;;)
        {
            auto object = objectNode();
            triples.push_back ({ subject, predicate, std::move (object) });
            skip();
            if (peek() != ',') return;
            ++at;
        }
    }

    Node objectNode()
    {
        skip();
        const auto c = peek();
        if (c == '<') return Node::iri (iriRef());
        if (c == '_' && peek (1) == ':') return blankLabel();
        if (c == '[') return blankNodePropertyList();
        if (c == '(') return collection();
        if (c == '"' || c == '\'') return stringLiteral();
        if (std::isdigit ((unsigned char) c) || c == '+' || c == '-' || (c == '.' && std::isdigit ((unsigned char) peek (1))))
            return numericLiteral();
        if (keyword ("true", false)) return Node::literal ("true", std::string (ns::xsd) + "boolean");
        if (keyword ("false", false)) return Node::literal ("false", std::string (ns::xsd) + "boolean");
        return Node::iri (prefixedName());
    }

    // A blank node or a collection inside another is read by calling back into the reader, so a
    // file of nothing but '[' would run the stack out and take the worker with it. No real LV2
    // file nests more than a few deep.
    static constexpr int maxNesting = 256;
    struct Nested
    {
        explicit Nested (Parser& parserToUse) : parser (parserToUse)
        {
            if (parser.nesting >= maxNesting) parser.fail ("nested too deeply");
            ++parser.nesting;
        }
        ~Nested() { --parser.nesting; }
        Parser& parser;
    };

    Node freshBlank() { return Node::blank (blankPrefix + "anon" + std::to_string (++anonymous)); }

    Node blankLabel()
    {
        at += 2;
        std::string name;
        while (at < text.size() && (isNameChar (text[at]) || text[at] == '.')) name += text[at++];
        while (! name.empty() && name.back() == '.') { name.pop_back(); --at; }
        if (name.empty()) fail ("empty blank node label");
        return Node::blank (blankPrefix + name);
    }

    Node blankNodePropertyList()
    {
        const Nested nested (*this);
        expect ('[');
        const auto node = freshBlank();
        skip();
        if (peek() != ']') predicateObjectList (node);
        expect (']');
        return node;
    }

    Node collection()
    {
        const Nested nested (*this);
        expect ('(');
        const auto first = std::string (ns::rdf) + "first", rest = std::string (ns::rdf) + "rest";
        const auto nil = Node::iri (std::string (ns::rdf) + "nil");
        Node head = nil, previous;
        for (;;)
        {
            skip();
            if (peek() == ')') { ++at; break; }
            if (at >= text.size()) fail ("unterminated collection");
            const auto cell = freshBlank();
            if (! previous.isValid()) head = cell;
            else triples.push_back ({ previous, Node::iri (rest), cell });
            auto item = objectNode();
            triples.push_back ({ cell, Node::iri (first), std::move (item) });
            previous = cell;
        }
        if (previous.isValid()) triples.push_back ({ previous, Node::iri (rest), nil });
        return head;
    }

    static void appendUtf8 (std::string& out, std::uint32_t c)
    {
        if (c < 0x80) out += (char) c;
        else if (c < 0x800) { out += (char) (0xc0 | (c >> 6)); out += (char) (0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { out += (char) (0xe0 | (c >> 12)); out += (char) (0x80 | ((c >> 6) & 0x3f)); out += (char) (0x80 | (c & 0x3f)); }
        else { out += (char) (0xf0 | (c >> 18)); out += (char) (0x80 | ((c >> 12) & 0x3f)); out += (char) (0x80 | ((c >> 6) & 0x3f)); out += (char) (0x80 | (c & 0x3f)); }
    }

    std::uint32_t hexDigits (int count)
    {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto c = peek();
            if (! std::isxdigit ((unsigned char) c)) fail ("bad \\u escape");
            value = value * 16 + (std::uint32_t) (std::isdigit ((unsigned char) c) ? c - '0' : std::tolower ((unsigned char) c) - 'a' + 10);
            ++at;
        }
        return value;
    }

    std::string iriRef()
    {
        if (peek() != '<') fail ("expected an IRI");
        ++at;
        std::string iri;
        for (;;)
        {
            if (at >= text.size()) fail ("unterminated IRI");
            const auto c = text[at++];
            if (c == '>') break;
            if (c == '\\')
            {
                const auto kind = peek();
                ++at;
                if (kind == 'u') appendUtf8 (iri, hexDigits (4));
                else if (kind == 'U') appendUtf8 (iri, hexDigits (8));
                else fail ("bad escape in an IRI");
            }
            else if (c == ' ' || c == '\n' || c == '<' || c == '"') fail ("bad character in an IRI");
            else iri += c;
        }
        return resolveIri (base, iri);
    }

    std::string prefixedName()
    {
        std::string prefix;
        while (at < text.size() && (isNameChar (text[at]) || text[at] == '.'))
            prefix += text[at++];
        if (peek() != ':')
            fail (prefix.empty() ? "expected a term" : "expected ':' in the prefixed name '" + prefix + "'");
        ++at;
        const auto found = prefixes.find (prefix);
        if (found == prefixes.end()) fail ("undeclared prefix '" + prefix + "'");
        std::string local;
        while (at < text.size())
        {
            const auto c = text[at];
            if (isNameChar (c) || c == '.' || c == ':') { local += c; ++at; }
            else if (c == '%' && std::isxdigit ((unsigned char) peek (1)) && std::isxdigit ((unsigned char) peek (2)))
            {
                local += text.substr (at, 3);
                at += 3;
            }
            else if (c == '\\' && at + 1 < text.size())
            {
                local += text[at + 1];
                at += 2;
            }
            else break;
        }
        // A name may hold dots but not end with one: that dot ends the statement.
        while (! local.empty() && local.back() == '.') { local.pop_back(); --at; }
        return found->second + local;
    }

    Node stringLiteral()
    {
        const auto quote = peek();
        const bool longForm = peek (1) == quote && peek (2) == quote;
        at += longForm ? 3 : 1;
        std::string value;
        for (;;)
        {
            if (at >= text.size()) fail ("unterminated string");
            const auto c = text[at];
            if (longForm && c == quote && peek (1) == quote && peek (2) == quote)
            {
                at += 3;
                // """a"""" ends with the string's own quote before the three.
                while (peek() == quote) { value += quote; ++at; }
                break;
            }
            if (! longForm && c == quote) { ++at; break; }
            if (! longForm && (c == '\n' || c == '\r')) fail ("line break in a short string");
            ++at;
            if (c != '\\') { value += c; continue; }
            const auto e = peek();
            ++at;
            switch (e)
            {
                case 't': value += '\t'; break;
                case 'b': value += '\b'; break;
                case 'n': value += '\n'; break;
                case 'r': value += '\r'; break;
                case 'f': value += '\f'; break;
                case '"': value += '"'; break;
                case '\'': value += '\''; break;
                case '\\': value += '\\'; break;
                case 'u': appendUtf8 (value, hexDigits (4)); break;
                case 'U': appendUtf8 (value, hexDigits (8)); break;
                default: fail ("bad escape in a string");
            }
        }
        if (peek() == '@')
        {
            ++at;
            std::string language;
            while (at < text.size() && (std::isalnum ((unsigned char) text[at]) || text[at] == '-')) language += text[at++];
            if (language.empty()) fail ("empty language tag");
            return Node::literal (std::move (value), {}, std::move (language));
        }
        if (peek() == '^' && peek (1) == '^')
        {
            at += 2;
            const auto type = peek() == '<' ? iriRef() : prefixedName();
            return Node::literal (std::move (value), type);
        }
        return Node::literal (std::move (value));
    }

    Node numericLiteral()
    {
        std::string number;
        if (peek() == '+' || peek() == '-') number += text[at++];
        while (std::isdigit ((unsigned char) peek())) number += text[at++];
        bool decimal = false, exponent = false;
        if (peek() == '.' && std::isdigit ((unsigned char) peek (1)))
        {
            decimal = true;
            number += text[at++];
            while (std::isdigit ((unsigned char) peek())) number += text[at++];
        }
        if (peek() == 'e' || peek() == 'E')
        {
            exponent = true;
            number += text[at++];
            if (peek() == '+' || peek() == '-') number += text[at++];
            if (! std::isdigit ((unsigned char) peek())) fail ("bad exponent");
            while (std::isdigit ((unsigned char) peek())) number += text[at++];
        }
        if (number.empty() || number == "+" || number == "-") fail ("bad number");
        const char* type = exponent ? "double" : decimal ? "decimal" : "integer";
        return Node::literal (std::move (number), std::string (ns::xsd) + type);
    }

    std::string_view text;
    std::size_t at = 0;
    std::string base;
    std::string blankPrefix;
    std::map<std::string, std::string> prefixes;
    std::vector<Triple>& triples;
    int anonymous = 0;
    int nesting = 0;
};
} // namespace

// -- The graph -----------------------------------------------------------------------------------

std::string Graph::keyOf (const Node& node)
{
    return (node.isBlank() ? "_" : node.isIri() ? "<" : "\"") + node.value;
}

void Graph::add (Triple triple)
{
    bySubject.emplace (keyOf (triple.subject), all.size());
    all.push_back (std::move (triple));
}

bool Graph::parse (std::string_view text, const std::string& baseIri, std::string& error)
{
    std::vector<Triple> read;
    Parser parser (text, baseIri, ++parses, read);
    try
    {
        parser.run();
    }
    catch (const SyntaxError& e)
    {
        error = baseIri + ":" + std::to_string (parser.line()) + ": " + e.message;
        return false;
    }
    all.reserve (all.size() + read.size());
    for (auto& triple : read) add (std::move (triple));
    return true;
}

bool Graph::parseFile (const std::filesystem::path& file, std::string& error)
{
    std::ifstream input (file, std::ios::binary);
    if (! input)
    {
        error = "cannot read " + pathText (file);
        return false;
    }
    std::ostringstream content;
    content << input.rdbuf();
    return parse (content.str(), fileUri (file), error);
}

std::vector<Node> Graph::objects (const Node& subject, std::string_view predicate) const
{
    // In the file's order, which is what a reader expects; the index does not keep it.
    std::vector<std::size_t> found;
    const auto range = bySubject.equal_range (keyOf (subject));
    for (auto it = range.first; it != range.second; ++it)
        if (all[it->second].predicate.value == predicate) found.push_back (it->second);
    std::sort (found.begin(), found.end());
    std::vector<Node> out;
    out.reserve (found.size());
    for (const auto index : found) out.push_back (all[index].object);
    return out;
}

std::optional<Node> Graph::object (const Node& subject, std::string_view predicate) const
{
    std::optional<std::size_t> best;
    const auto range = bySubject.equal_range (keyOf (subject));
    for (auto it = range.first; it != range.second; ++it)
        if (all[it->second].predicate.value == predicate && (! best || it->second < *best))
            best = it->second;
    if (! best) return std::nullopt;
    return all[*best].object;
}

std::vector<Node> Graph::subjects (std::string_view predicate, const Node& object) const
{
    std::vector<Node> out;
    for (const auto& t : all)
        if (t.predicate.value == predicate && t.object == object)
            out.push_back (t.subject);
    return out;
}

bool Graph::has (const Node& subject, std::string_view predicate, const Node& object) const
{
    const auto range = bySubject.equal_range (keyOf (subject));
    for (auto it = range.first; it != range.second; ++it)
        if (all[it->second].predicate.value == predicate && all[it->second].object == object) return true;
    return false;
}

std::vector<Node> Graph::list (const Node& head) const
{
    std::vector<Node> out;
    const auto first = std::string (ns::rdf) + "first", rest = std::string (ns::rdf) + "rest";
    const auto nil = std::string (ns::rdf) + "nil";
    auto cell = head;
    for (int guard = 0; guard < 100000 && cell.isValid() && cell.value != nil; ++guard)
    {
        auto item = object (cell, first);
        if (! item) break;
        out.push_back (std::move (*item));
        const auto next = object (cell, rest);
        if (! next) break;
        cell = *next;
    }
    return out;
}

} // namespace conspire::host::worker::ttl
