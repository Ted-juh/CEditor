#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

// Both the original characterisation and the migration check must see the same files.
namespace moCorpus
{
namespace fs = std::filesystem;

inline std::string read (const fs::path& file)
{
    std::ifstream stream (file, std::ios::binary);
    if (!stream) throw std::runtime_error ("cannot read document");
    const auto length = fs::file_size (file);
    if (length > 0x7fffffff) throw std::runtime_error ("document too large for fromUTF8");
    std::string input (static_cast<size_t> (length), 0);
    if (!stream.read (input.data(), static_cast<std::streamsize> (length)))
        throw std::runtime_error ("incomplete document read");
    return input;
}

template<class Visitor>
size_t forEachDocument (Visitor visit)
{
    size_t total = 0;
    for (auto folder : { "panels", "profiles", "sets", "qa", "tests/fixtures", "web/test/fixtures" })
    {
        std::vector<fs::path> files;
        for (auto& entry : fs::recursive_directory_iterator (folder))
        {
            if (!entry.is_regular_file()) continue;
            const auto ext = entry.path().extension();
            if (ext == ".json" || ext == ".conspire" || ext == ".mo-anim" || ext == ".conspirepkg" || ext == ".cemodule")
                files.push_back (entry.path());
        }
        if (files.empty()) throw std::runtime_error (std::string ("empty corpus folder: ") + folder);
        std::sort (files.begin(), files.end());
        for (const auto& file : files) visit (file);
        std::cout << folder << " " << files.size() << std::endl;
        total += files.size();
    }
    return total;
}
}
