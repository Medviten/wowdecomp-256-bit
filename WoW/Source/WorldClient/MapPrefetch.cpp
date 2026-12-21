#include "WoW/Source/WorldClient/MapPrefetch.h"
#include <cctype>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_set>
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/Storm/H/storm.h"

// Custom: the whole file is fork code (see MapPrefetch.h)

namespace {

enum class Kind : uint8_t {
    Plain, // read only
    Adt,   // names its textures, models and buildings
    Wmo,   // root: names its groups, textures and doodads
    M2     // names its textures
};

struct Pending {
    std::string name;
    Kind kind;
};

struct Read {
    CAsyncObject* object;
    uint8_t* buffer;
    uint32_t size;
    Kind kind;
    std::string name;
    uint32_t generation;
};

constexpr uint32_t MaxInFlight = 8;      // the blocking load at the switch waits for whatever is still in flight
constexpr uint32_t FrameBudgetMs = 2;    // file opens per frame (a cold open touches the disk)
constexpr uint32_t MaxFiles = 8000;
constexpr uint32_t MaxRunMs = 120000;    // a hint nobody follows stops on its own

std::deque<Pending> s_queue;
std::unordered_set<std::string> s_seen;
uint32_t s_inFlight;
uint32_t s_files;
uint64_t s_bytes;
uint32_t s_startTime;
uint32_t s_generation; // reads from an earlier run don't queue names into a later one
bool s_handlerAdded;

std::string Key(const std::string& name) {
    std::string key = name;

    for (char& c : key) {
        c = c == '/' ? '\\' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }

    return key;
}

void Queue(const std::string& name, Kind kind) {
    if (name.empty() || s_files + s_queue.size() >= MaxFiles || !s_seen.insert(Key(name)).second) {
        return;
    }

    s_queue.push_back({ name, kind });
}

// ADTs and WMOs may name models .mdx or .mdl; the files are .m2, with their first view in <name>00.skin
void QueueModel(std::string name) {
    size_t dot = name.find_last_of('.');

    if (dot == std::string::npos) {
        return;
    }

    name.resize(dot);
    Queue(name + ".m2", Kind::M2);
    Queue(name + "00.skin", Kind::Plain);
}

void QueueNames(const uint8_t* data, uint32_t size, bool models, bool textureSpecular) {
    const char* p = reinterpret_cast<const char*>(data);
    const char* end = p + size;

    while (p < end) {
        size_t length = strnlen(p, end - p);

        if (length) {
            std::string name(p, length);

            if (models) {
                QueueModel(name);
            } else {
                Queue(name, Kind::Plain);

                // Terrain layers draw with a _s specular texture when it exists
                if (textureSpecular && name.size() > 4) {
                    Queue(name.substr(0, name.size() - 4) + "_s.blp", Kind::Plain);
                }
            }
        }

        p += length + 1;
    }
}

uint32_t Tag(const char* id) {
    return (uint32_t(uint8_t(id[0])) << 24) | (uint32_t(uint8_t(id[1])) << 16) | (uint32_t(uint8_t(id[2])) << 8)
        | uint32_t(uint8_t(id[3]));
}

uint32_t U32(const uint8_t* p) {
    uint32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

void ParseChunks(const Read& read) {
    const uint8_t* data = read.buffer;
    uint32_t at = 0;

    while (at + 8 <= read.size) {
        uint32_t id = U32(data + at);
        uint32_t size = U32(data + at + 4);
        const uint8_t* body = data + at + 8;

        if (size > read.size - at - 8) {
            break;
        }

        if (read.kind == Kind::Adt) {
            if (id == Tag("MTEX")) {
                QueueNames(body, size, false, true);
            } else if (id == Tag("MMDX")) {
                QueueNames(body, size, true, false);
            } else if (id == Tag("MWMO")) {
                const char* p = reinterpret_cast<const char*>(body);
                const char* end = p + size;

                while (p < end) {
                    size_t length = strnlen(p, end - p);

                    if (length) {
                        Queue(std::string(p, length), Kind::Wmo);
                    }

                    p += length + 1;
                }
            }
        } else if (read.kind == Kind::Wmo) {
            if (id == Tag("MOHD") && size >= 8) {
                uint32_t groups = U32(body + 4);
                std::string stem = read.name.substr(0, read.name.size() - 4);
                char suffix[16];

                for (uint32_t i = 0; i < groups && i < 512; i++) {
                    SStrPrintf(suffix, sizeof(suffix), "_%03u.wmo", i);
                    Queue(stem + suffix, Kind::Plain);
                }
            } else if (id == Tag("MOTX")) {
                QueueNames(body, size, false, false);
            } else if (id == Tag("MODN")) {
                QueueNames(body, size, true, false);
            }
        }

        at += 8 + size;
    }
}

// MD20 header: textures (count, offset) at 0x50; each 16 bytes, type 0 naming its file at (length, offset) +8
void ParseM2(const Read& read) {
    const uint8_t* data = read.buffer;

    if (read.size < 0x58 || memcmp(data, "MD20", 4) != 0) {
        return;
    }

    uint32_t count = U32(data + 0x50);
    uint32_t offset = U32(data + 0x54);

    for (uint32_t i = 0; i < count && i < 64 && offset + 16 * (i + 1) <= read.size; i++) {
        const uint8_t* texture = data + offset + 16 * i;
        uint32_t length = U32(texture + 8);
        uint32_t nameOffset = U32(texture + 12);

        if (U32(texture) == 0 && length > 1 && length < 260 && nameOffset + length <= read.size) {
            Queue(std::string(reinterpret_cast<const char*>(data + nameOffset), strnlen(reinterpret_cast<const char*>(data + nameOffset), length)), Kind::Plain);
        }
    }
}

void ReadDone(void* param) {
    Read* read = static_cast<Read*>(param);
    s_inFlight--;

    if (read->generation == s_generation) {
        s_bytes += read->size;

        if (read->kind == Kind::M2) {
            ParseM2(*read);
        } else if (read->kind != Kind::Plain) {
            ParseChunks(*read);
        }
    }

    AsyncFileReadDestroyObject(read->object);
    delete[] read->buffer;
    delete read;
}

// Runs after the async readers' finished files each frame (on the main thread)
void PumpQueue() {
    if (s_queue.empty() || AsyncFileReadIsWaiting()) {
        return;
    }

    uint32_t start = OsGetAsyncTimeMs();

    if (start - s_startTime > MaxRunMs) {
        s_queue.clear();
        return;
    }

    while (!s_queue.empty() && s_inFlight < MaxInFlight && OsGetAsyncTimeMs() - start < FrameBudgetMs) {
        Pending next = s_queue.front();
        s_queue.pop_front();

        SFileImpl* file = nullptr;

        if (!SFileOpenFile(next.name.c_str(), &file) || !file) {
            continue;
        }

        uint32_t size = SFileGetFileSize(file, nullptr);

        if (!size) {
            SFileCloseFile(file);
            continue;
        }

        Read* read = new Read{ AsyncFileReadAllocObject(), new uint8_t[size], size, next.kind, next.name, s_generation };
        read->object->m_file = file;
        read->object->m_buffer = read->buffer;
        read->object->m_size = size;
        read->object->m_userArg = read;
        read->object->m_userPostloadCallback = reinterpret_cast<void*>(&ReadDone);
        s_inFlight++;
        s_files++;
        AsyncFileReadObject(read->object, 0);
    }
}

}

void MapPrefetchStart(const char* mapDirectory, const C3Vector& position) {
    if (!s_handlerAdded) {
        AsyncFileReadAddPollHandler(PumpQueue);
        s_handlerAdded = true;
    }

    s_queue.clear();
    s_seen.clear();
    s_files = 0;
    s_bytes = 0;
    s_startTime = OsGetAsyncTimeMs();
    s_generation++;

    char name[256];
    const char* extensions[] = { "wdt", "tex", "wdl" };

    for (const char* extension : extensions) {
        SStrPrintf(name, sizeof(name), "World\\Maps\\%s\\%s.%s", mapDirectory, mapDirectory, extension);
        // A map without terrain (the Deeprun Tram) names its one building in the WDT, as an ADT does
        Queue(name, extension == extensions[0] ? Kind::Adt : Kind::Plain);
    }

    // The arrival tile first, then the ring around it. shortcut: plain tiles only, no terrain swaps or seamless
    // templates (a lift's destination has neither so far); follow CMap::LoadArea's choices if one ever does.
    const float tileSize = 1600.0f / 3.0f;
    int32_t ax = static_cast<int32_t>(32.0f - position.y / tileSize);
    int32_t ay = static_cast<int32_t>(32.0f - position.x / tileSize);

    for (int32_t ring = 0; ring <= 1; ring++) {
        for (int32_t y = ay - ring; y <= ay + ring; y++) {
            for (int32_t x = ax - ring; x <= ax + ring; x++) {
                if ((x == ax - ring || x == ax + ring || y == ay - ring || y == ay + ring) && x >= 0 && x < 64
                    && y >= 0 && y < 64) {
                    SStrPrintf(name, sizeof(name), "World\\Maps\\%s\\%s_%d_%d.adt", mapDirectory, mapDirectory, x, y);
                    Queue(name, Kind::Adt);
                }
            }
        }
    }
}

void MapPrefetchStop(char* summary, uint32_t size) {
    SStrPrintf(summary, size, "prefetch: %u files (%.1f MB) read or reading, %u not reached, %u ms since the hint",
        s_files, static_cast<double>(s_bytes) / (1024.0 * 1024.0), static_cast<uint32_t>(s_queue.size()),
        OsGetAsyncTimeMs() - s_startTime);
    s_queue.clear();
}
