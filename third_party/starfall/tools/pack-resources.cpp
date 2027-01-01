#include "../src/BuiltinAssets.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace Resources::Builtin;

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 1;
    struct File { Entry entry; std::vector<char> data; };
    std::vector<File> files;
    for (const auto& asset : assets) {
        std::ifstream source(asset.path.data(), std::ios::binary | std::ios::ate);
        auto length = source.tellg();
        if (length <= 0 || length > 128 * 1024 * 1024) {
            std::cerr << "Missing or invalid asset: " << asset.path << '\n';
            return 1;
        }
        File file{{mixId(asset.name()), 0, static_cast<std::uint32_t>(length)}, {}};
        file.data.resize(file.entry.length);
        if (!source.seekg(0).read(file.data.data(), file.data.size())) return 1;
        files.push_back(std::move(file));
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) {
        return static_cast<std::int32_t>(a.entry.id) < static_cast<std::int32_t>(b.entry.id);
    });
    std::uint32_t total = 0, flags = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
        auto& entry = files[i].entry;
        if (i && entry.id == files[i-1].entry.id) return 1;
        entry.offset = total;
        total += entry.length;
    }
    std::uint16_t count = static_cast<std::uint16_t>(files.size());
    std::ofstream out(std::filesystem::path(argv[1]), std::ios::binary);
    if (!out) {
        std::wcerr << L"Cannot open output: " << argv[1] << L'\n';
        return 1;
    }
    auto write = [&](const auto& value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
    write(flags);
    write(count);
    write(total);
    for (const auto& file : files) write(file.entry);
    for (const auto& file : files) out.write(file.data.data(), file.data.size());
    out.close();
    return out ? 0 : 1;
}
