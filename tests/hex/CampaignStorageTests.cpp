// Uses real OLE structured storage in memory, without starting the game or
// touching any player saves. Only the frame/session callbacks are test doubles.
#include "hex/starfall/CampaignStorage.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

namespace {
std::string snapshot, staged;
bool captureOk = true, stageOk = true;
unsigned calls = 0;
}

namespace HexRuntime {
bool captureCampaign(std::string& data) {
    data = snapshot;
    return captureOk;
}
bool stageCampaign(const std::string& data) {
    ++calls;
    if (!stageOk) return false;
    staged = data;
    return true;
}
}

namespace {
using namespace HexRuntime::CampaignStorage;

void reject(IStorage* storage, bool hasPassives = true) {
    const auto before = calls;
    const auto prior = staged;
    CHECK(!load(storage, hasPassives));
    CHECK(calls == before && staged == prior);
}

void reopen(ILockBytes* bytes, IStorage*& storage, DWORD access) {
    CHECK(storage->Commit(STGC_DEFAULT) == S_OK);
    storage->Release();
    storage = nullptr;
    CHECK(StgOpenStorageOnILockBytes(bytes, nullptr, access | STGM_SHARE_EXCLUSIVE,
                                    nullptr, 0, &storage) == S_OK);
}

void roundTrip(ILockBytes* bytes, IStorage*& storage) {
    staged = "previous game";
    CHECK(load(storage, false) && staged.empty());
    CHECK(writeStream(storage, L"CONTENTS", "world"));
    CHECK(save(storage));
    CHECK(load(storage, true) && staged.empty());
    snapshot = std::string("HX5\0binary\xff", 11);
    CHECK(save(storage));
    reopen(bytes, storage, STGM_READWRITE);
    CHECK(load(storage, true) && staged == snapshot);
    reject(storage, false); // No vanilla fallback without Starfall.Passives.
    CHECK(load(storage, true) && staged == snapshot);

    captureOk = false;
    snapshot = "uncommitted frame";
    CHECK(!save(storage));
    captureOk = true;
    CHECK(load(storage, true) && staged != snapshot);
    stageOk = false;
    CHECK(!load(storage, true));
    stageOk = true;

    snapshot = "x";
    CHECK(save(storage));
    CHECK(load(storage, true) && staged == snapshot);
    snapshot.clear();
    CHECK(save(storage));
    reopen(bytes, storage, STGM_READWRITE);
    CHECK(load(storage, false) && staged.empty());
    std::string world;
    CHECK(readStream(storage, L"CONTENTS", 16, world) && world == "world");
    CHECK(readStream(storage, markerName, markerBytes, world) && world.empty());
    CHECK(readStream(storage, dataName, maxBytes, world) && world.empty());
    std::puts("PASS campaign storage: vanilla, reopen, binary, callbacks, overwrite");
}

void corruption(IStorage* storage) {
    snapshot = "ordered hand";
    CHECK(save(storage));
    CHECK(storage->DestroyElement(dataName) == S_OK);
    reject(storage);
    CHECK(save(storage));
    CHECK(storage->DestroyElement(markerName) == S_OK);
    reject(storage);
    CHECK(save(storage));
    for (const auto& content : {std::string(), snapshot.substr(1), snapshot + "!", std::string("ordered sand")}) {
        CHECK(writeStream(storage, dataName, content));
        reject(storage);
    }
    CHECK(writeStream(storage, dataName, snapshot));
    const auto tag = marker(snapshot);
    CHECK(tag.size() == markerBytes && tag.substr(0, 4) == "HXC\1");
    CHECK(tag.substr(4, 4) == std::string("\x0c\0\0\0", 4));
    for (const auto& content : {std::string(), tag.substr(1), tag + "!"}) {
        CHECK(writeStream(storage, markerName, content));
        reject(storage);
    }
    for (size_t i = 0; i < markerBytes; ++i) {
        std::string bad = tag;
        bad[i] ^= 1;
        CHECK(writeStream(storage, markerName, bad));
        reject(storage);
    }
    CHECK(save(storage));
    CHECK(load(storage, true) && staged == snapshot);
    std::puts("PASS campaign storage: missing stream, truncation, trailing bytes, checksum, marker");
}

void limits(ILockBytes* bytes, IStorage*& storage) {
    snapshot.assign(maxBytes, '\x80');
    CHECK(save(storage));
    CHECK(load(storage, true) && staged == snapshot);
    snapshot.push_back('!');
    CHECK(!save(storage));
    CHECK(writeStream(storage, dataName, snapshot));
    CHECK(writeStream(storage, markerName, marker(snapshot)));
    reject(storage);
    snapshot = "valid";
    CHECK(save(storage));
    reopen(bytes, storage, STGM_READ);
    CHECK(load(storage, true) && staged == snapshot);
    CHECK(!save(storage));
    snapshot.clear();
    CHECK(!save(storage));
    CHECK(load(storage, true) && staged == "valid");
    CHECK(!save(nullptr));
    reject(nullptr);
    std::puts("PASS campaign storage: size limits, read-only container, null storage");
}
}

int main() {
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    ILockBytes* bytes = nullptr;
    IStorage* storage = nullptr;
    CHECK(CreateILockBytesOnHGlobal(nullptr, TRUE, &bytes) == S_OK);
    CHECK(StgCreateDocfileOnILockBytes(bytes, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE,
                                      0, &storage) == S_OK);
    roundTrip(bytes, storage);
    corruption(storage);
    limits(bytes, storage);
    storage->Release();
    bytes->Release();
    CoUninitialize();
}
