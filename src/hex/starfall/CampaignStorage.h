#pragma once

#include <objbase.h>
#include <cstdint>
#include <memory>
#include <string>

namespace HexRuntime {
// Called synchronously at the native save/load boundary, never at the request
// hook. Empty means a vanilla save. Rejecting either callback aborts the operation.
bool captureCampaign(std::string& data);
bool stageCampaign(const std::string& data);

namespace CampaignStorage {
inline constexpr wchar_t dataName[] = L"HEXCore.Campaign";
inline constexpr wchar_t markerName[] = L"HEXCore.Campaign.Enabled";
inline constexpr ULONG maxBytes = 4u * 1024u * 1024u;
inline constexpr ULONG markerBytes = 12;

// HXC, container version 1, payload length and FNV-1a checksum (little endian).
// The marker is a separate stream so removing either part is detectable.
inline std::string marker(const std::string& data) {
    std::uint32_t hash = 2166136261u;
    for (unsigned char c : data) hash = (hash ^ c) * 16777619u;
    std::string bytes = "HXC\1";
    for (std::uint32_t word : {static_cast<std::uint32_t>(data.size()), hash})
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>((word >> shift) & 0xff));
    return bytes;
}

struct ReleaseStream {
    void operator()(IStream* stream) const { stream->Release(); }
};
using Stream = std::unique_ptr<IStream, ReleaseStream>;

inline bool writeStream(IStorage* storage, const wchar_t* name, const std::string& data) {
    IStream* raw = nullptr;
    if (storage->CreateStream(name, STGM_CREATE | STGM_WRITE | STGM_SHARE_EXCLUSIVE,
                              0, 0, &raw) != S_OK || !raw) return false;
    Stream stream(raw);
    ULONG written = 0;
    const auto size = static_cast<ULONG>(data.size());
    return stream->Write(data.data(), size, &written) == S_OK && written == size
        && stream->Commit(STGC_DEFAULT) == S_OK;
}

inline bool removeStream(IStorage* storage, const wchar_t* name) {
    const auto hr = storage->DestroyElement(name);
    return hr == S_OK || hr == STG_E_FILENOTFOUND;
}

inline bool save(IStorage* storage) noexcept {
    try {
        std::string data;
        if (!storage || !captureCampaign(data) || data.size() > maxBytes) return false;
        // A reused slot must not turn a later ordinary save into an enhanced one.
        if (data.empty()) return removeStream(storage, dataName) && removeStream(storage, markerName);
        // The engine owns the outer transaction and writes CONTENTS afterwards.
        return writeStream(storage, markerName, marker(data)) && writeStream(storage, dataName, data);
    } catch (...) {
        return false;
    }
}

inline bool readStream(IStorage* storage, const wchar_t* name, ULONG limit, std::string& data) {
    IStream* raw = nullptr;
    const auto hr = storage->OpenStream(name, nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &raw);
    data.clear();
    if (hr == STG_E_FILENOTFOUND) return true;
    if (hr != S_OK || !raw) return false;
    Stream stream(raw);
    STATSTG stat{};
    // An existing zero-byte stream is corrupt, not an absent stream.
    if (stream->Stat(&stat, STATFLAG_NONAME) != S_OK || !stat.cbSize.QuadPart
        || stat.cbSize.QuadPart > limit) return false;
    const auto size = stat.cbSize.LowPart;
    data.resize(size);
    ULONG read = 0;
    return stream->Read(data.data(), size, &read) == S_OK && read == size;
}

inline bool load(IStorage* storage, bool hasPassives) noexcept {
    try {
        std::string tag, data;
        if (!storage || !readStream(storage, markerName, markerBytes, tag)
            || !readStream(storage, dataName, maxBytes, data)) return false;
        // Enhanced saves always include Starfall's native health projections.
        if (tag.empty() && data.empty()) return stageCampaign(data);
        return hasPassives && !data.empty() && tag == marker(data) && stageCampaign(data);
    } catch (...) {
        return false;
    }
}
} // namespace CampaignStorage
} // namespace HexRuntime
