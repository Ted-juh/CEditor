#include "cb/Files.h"
#include "cb/Process.h"
#include "cb/Text.h"

#include <chrono>
#include <thread>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
int failures = 0, checks = 0;
void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("FAIL %s\n", what.c_str()); }
}
}

int main()
{
    // Base64: RFC 4648's examples, every byte value, and refusals.
    const char* plain[] = { "", "f", "fo", "foo", "foob", "fooba", "foobar" };
    const char* coded[] = { "", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy" };
    for (int i = 0; i < 7; ++i)
    {
        check (cb::toBase64 (plain[i]) == coded[i], std::string ("base64 of ") + plain[i]);
        check (cb::fromBase64 (coded[i]) == std::string (plain[i]), std::string ("base64 back to ") + plain[i]);
    }
    std::string all;
    for (int b = 0; b < 256; ++b) all += char (b);
    check (cb::fromBase64 (cb::toBase64 (all)) == all, "every byte round-trips");
    check (! cb::fromBase64 ("Zm9"), "length not a multiple of 4 refused");
    check (! cb::fromBase64 ("Zm=v"), "padding in the middle refused");
    check (! cb::fromBase64 ("Zm9*"), "foreign character refused");

    // Paths keep UTF-8 whole.
    const std::string name = "Synth \xE2\x99\xAF \xC3\xA9t\xC3\xA9 \xF0\x9F\x8E\xB9.conspire";
    check (cb::utf8FromPath (cb::pathFromUtf8 (name)) == name, "UTF-8 path round trip");
    check (cb::lowerExtension (cb::pathFromUtf8 ("A/B.PNG")) == "png", "lower extension");
    check (cb::lowerExtension (cb::pathFromUtf8 ("noext")).empty(), "no extension");

    // Files: written whole, read back, replaced, times.
    const auto folder = std::filesystem::temp_directory_path() / cb::pathFromUtf8 ("cb-tests \xE2\x99\xAF");
    std::filesystem::remove_all (folder);
    const auto file = folder / cb::pathFromUtf8 ("sub/" + name);
    check (cb::writeFileAtomically (file, "first"), "write makes folders");
    check (cb::readFile (file) == std::string ("first"), "read back");
    check (cb::writeFileAtomically (file, std::string ("second\0bytes", 12)), "replace");
    check (cb::readFile (file) == std::string ("second\0bytes", 12), "replaced whole, with a zero byte");
    int leftovers = 0;
    for (auto& e : std::filesystem::directory_iterator (file.parent_path()))
        if (e.path() != file) ++leftovers;
    check (leftovers == 0, "no temporary file left beside it");
    const auto when = cb::modifiedTimeIso (file);
    check (when && when->size() == 24 && (*when)[10] == 'T' && when->back() == 'Z', "ISO time " + when.value_or ("none"));
    check (! cb::readFile (folder / "missing"), "missing file reads as nothing");
    check (! cb::writeFileAtomically (file / "inside-a-file", "x"), "a file cannot be a folder");
    std::filesystem::remove_all (folder);

    {
        // Cuts land between characters: "é" and "€" are two and three bytes.
        namespace txt = conspire::txt;
        const std::string text = "caf\xC3\xA9 \xE2\x82\xAC" "5";
        check (txt::substring (text, 0, 4) == "caf" && txt::substring (text, 0, 5) == "caf\xC3\xA9", "a cut does not split a character");
        check (txt::substring (text, 0, 7) + txt::substring (text, 7) == text, "  and the two sides of a cut still make the whole");
        check (txt::dropLastCharacters (text, 2) == "caf\xC3\xA9 " && txt::getLastCharacters (text, 2) == "\xE2\x82\xAC" "5", "  from the end too");
        check (txt::substring ("abcdef", 2, 4) == "cd" && txt::getLastCharacters ("abc", -1).empty(), "plain text is cut where asked; a negative count is none");
    }

    check (! cb::programFolder().empty(), "program folder found");
    check (cb::dataFolder ("CONspire").filename() == "CONspire", "data folder ends in the program");

    {
        // A program run and read to its end: output from both streams, and its exit code.
       #if defined(_WIN32)
        std::vector<std::string> command { "cmd", "/c", "echo out& echo err 1>&2& exit 3" };
       #else
        std::vector<std::string> command { "/bin/sh", "-c", "echo out; echo err 1>&2; exit 3" };
       #endif
        cb::ChildProcess child;
        check (child.start (command), "child started");
        std::string text;
        for (int i = 0; i < 500 && child.isRunning(); ++i) { text += child.read(); std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
        text += child.read();
        check (text.find ("out") != std::string::npos && text.find ("err") != std::string::npos, "both streams read: " + text);
        check (child.exitCode() == 3, "exit code 3");
        cb::ChildProcess missing;
        const bool started = missing.start ({ "/no/such/program-here" });
        for (int i = 0; i < 200 && started && missing.isRunning(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (5));
        check (! started || missing.exitCode() != 0, "a missing program fails");

       #if ! defined(_WIN32)
        // kill() ends what the program started too: the shell's own child would otherwise go on
        // for a minute after the shell had gone.
        cb::ChildProcess tree;
        check (tree.start ({ "/bin/sh", "-c", "sleep 60 & echo $!; wait" }), "a program with a child of its own started");
        std::string said;
        for (int i = 0; i < 500 && said.find ('\n') == std::string::npos; ++i) { said += tree.read(); std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
        const int grandchild = std::atoi (said.c_str());
        // Running, and not merely waiting to be collected ("Z").
        const auto alive = "ps -o state= -p " + std::to_string (grandchild) + " | grep -qv Z";
        check (grandchild > 0 && std::system (alive.c_str()) == 0, "its child runs");
        tree.kill();
        for (int i = 0; i < 500 && tree.isRunning(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (10));
        bool gone = false;
        for (int i = 0; i < 200 && ! gone; ++i) { gone = std::system (alive.c_str()) != 0; std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
        check (! tree.isRunning() && gone, "kill ends the program and the child it started");

        // Also when the program has ended and left its child running, and when the child takes
        // no notice of being asked to stop (the shell hands that on to what it starts).
        cb::ChildProcess left;
        check (left.start ({ "/bin/sh", "-c", "trap '' TERM; sleep 60 & echo $!" }), "a program that leaves a child behind started");
        said.clear();
        for (int i = 0; i < 500 && said.find ('\n') == std::string::npos; ++i) { said += left.read(); std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
        for (int i = 0; i < 500 && left.isRunning(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (10));
        const auto orphanAlive = "ps -o state= -p " + std::to_string (std::atoi (said.c_str())) + " | grep -qv Z";
        check (std::atoi (said.c_str()) > 0 && ! left.isRunning() && left.exitCode() == 0 && std::system (orphanAlive.c_str()) == 0,
               "the program has ended and its child runs on");
        left.kill();
        gone = false;
        for (int i = 0; i < 200 && ! gone; ++i) { gone = std::system (orphanAlive.c_str()) != 0; std::this_thread::sleep_for (std::chrono::milliseconds (10)); }
        check (gone && left.exitCode() == 0, "kill ends a child left behind by a program that has ended");
       #endif
    }

    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
