#include "MapLowDetail.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/CMath.h"
#include "WoW/Source/WorldClient/CWorldOcclusion.h"
#include "WoW/Source/WorldClient/FVBBList.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/MapArea.h"
#include "WoW/Source/WorldClient/MapObj.h"
#include "WoW/Source/WorldClient/MapObjDef.h"
#include "WoW/Source/WorldClient/World.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Gx.h"
#include "WoW/Source/WorldClient/DayNight__DNInfo.h"
#include "Engine/Source/Gx/CGxVertexPC.h"
#include "WoW/Source/DB/DBClient/DBClient.h"

// Custom: seamless continents (WHE F-164): the continents of the frames near the player's are drawn on the horizon,
// shifted into the player's frame, so a continent across the sea shows long before its handoff instead of appearing
// at it. World\Maps\SeamlessFrames.txt (seamless_seas.py) holds "wrap <columns> <rows>", then "<map> <column> <row>":
// each map's frame offset in the atlas, in ADT tiles, continents first. These belong to CMap::s_lowDetail: its Load,
// Purge, Unload and CullHorizonAreas handle them too.
static const uint32_t MAX_LOW_DETAIL_NEIGHBORS = 24;
static CMapLowDetail s_neighbors[MAX_LOW_DETAIL_NEIGHBORS];
static uint32_t s_neighborCount;

// d across a wrap of `period` tiles: the copy nearest 0
static int32_t WrapNearest(int32_t d, int32_t period) {
    if (period <= 0) {
        return d;
    }

    d = ((d % period) + period) % period;
    return d > period / 2 ? d - period : d;
}

// shortcut: picks the neighbours by the view distance at map load, so a far clip raised later shows no more of them
// until the next map change (a reload on SetFarClip would fix that).
static void LoadNeighbors() {
    SFileImpl* file = nullptr;

    if (!SFileOpenFile("World\\Maps\\SeamlessFrames.txt", &file) || !file) {
        return;
    }

    std::string text(SFileGetFileSize(file, nullptr), '\0');
    uint32_t read = 0;
    SFileReadFile(file, text.data(), static_cast<uint32_t>(text.size()), &read, nullptr, 0);
    SFileCloseFile(file);
    text.resize(read);

    struct Frame {
        int32_t map;
        int32_t column;
        int32_t row;
    };

    std::vector<Frame> frames;
    int32_t wrapColumns = 0;
    int32_t wrapRows = 0;
    const char* p = text.c_str();
    int32_t used = 0;

    if (std::sscanf(p, " wrap %d %d%n", &wrapColumns, &wrapRows, &used) == 2) {
        p += used;
    }

    for (Frame f; std::sscanf(p, " %d %d %d%n", &f.map, &f.column, &f.row, &used) == 3; p += used) {
        frames.push_back(f);
    }

    const Frame* own = nullptr;

    for (const Frame& f : frames) {
        if (f.map == s_mapId) {
            own = &f;
            break;
        }
    }

    if (!own) {
        return;
    }

    // frames whose 64 x 64 tiles come within the horizon's reach of the player's frame
    int32_t reach = static_cast<int32_t>(World::s_horizonFarClipScale * World::s_farClip / 533.33331f) + 1;
    std::vector<std::pair<int32_t, int32_t>> seen = { { 0, 0 } };

    for (const Frame& f : frames) {
        if (s_neighborCount >= MAX_LOW_DETAIL_NEIGHBORS) {
            break;
        }

        int32_t dc = WrapNearest(f.column - own->column, wrapColumns);
        int32_t dr = WrapNearest(f.row - own->row, wrapRows);

        // one WDL a frame: a continent's sea map shares its frame (and a copy of its WDL)
        if (std::find(seen.begin(), seen.end(), std::make_pair(dc, dr)) != seen.end()) {
            continue;
        }

        if (std::max(std::abs(dc), std::abs(dr)) - 64 > reach) {
            continue;
        }

        MapRec* rec = g_mapDB.GetRecord(f.map);

        if (!rec) {
            continue;
        }

        seen.emplace_back(dc, dr);
        CMapLowDetail& detail = s_neighbors[s_neighborCount];
        // atlas columns run along world -y, rows along world -x (as the sea maps' WorldMapTransforms)
        detail.m_shift = C3Vector(static_cast<float>(-dr) * 533.33331f, static_cast<float>(-dc) * 533.33331f, 0.0f);
        char path[256];
        SStrPrintf(path, sizeof(path), "World\\Maps\\%s", rec->m_directory);
        detail.Load(path, rec->m_directory);
        bool any = detail.m_mapObjDefCount != 0;

        for (uint32_t i = 0; i < 4096 && !any; i++) {
            any = detail.m_areas[i] != nullptr;
        }

        if (any) {
            s_neighborCount++;
        } else {
            detail.Unload(); // an open sea's empty WDL
        }
    }
}

// VERIFY: 3763adce auto
// OFFSET: 0x007C06E0
CMapAreaLow::CMapAreaLow() {
    this->m_sphere.r = 0.0f;
    this->m_index.x = 0;
    this->m_index.y = 0;
    this->m_horizonLink.m_prevLink = nullptr;
    this->m_horizonLink.m_next = nullptr;
    this->m_indexCount = 0;
    this->m_block = nullptr;
    this->m_flags = 0;
    this->m_heights = nullptr;
    this->m_holes = nullptr;
}

// VERIFY: 0b659a65 auto
// OFFSET: 0x007CC2C0
CMapLowDetail::CMapLowDetail() {
    this->m_data = nullptr;
    this->m_mapObjNames = nullptr;
    this->m_mapObjNameOffsets = nullptr;
    this->m_mapObjDefs = nullptr;
    this->m_mapObjDefCount = 0;
    this->m_areaOffsets = nullptr;
    memset(this->m_areas, 0, sizeof(this->m_areas));
}

// OFFSET: 0x007CBFE0
void CMapLowDetail::Purge() {
    for (uint32_t i = 0; i < 4096; i++) {
        CMapAreaLow* areaLow = this->m_areas[i];

        if (areaLow) {
            if (areaLow->m_block) {
                CMap::s_vbbList.Release(areaLow->m_block);
            }

            this->m_areas[i]->m_block = nullptr;
        }
    }

    // Custom: the seamless neighbours' horizon areas (LoadNeighbors)
    if (this == &CMap::s_lowDetail) {
        for (uint32_t i = 0; i < s_neighborCount; i++) {
            s_neighbors[i].Purge();
        }
    }
}

// VERIFY: 3b80ddc7 manual
// OFFSET: 0x007CC0B0
void CMapLowDetail::CullHorizonAreas(const C3Vector* pos) {
    // Custom: in this WDL's own frame (m_shift: a seamless neighbour's place in the player's frame)
    float y = -(pos->y - this->m_shift.y - 17066.666f);
    float x = -(pos->x - this->m_shift.x - 17066.666f) * 0.029999999f;
    int32_t row = CMath::fint_(x - 0.5f);
    y = y * 0.029999999f;
    int32_t col = CMath::fint_(y - 0.5f);
    int32_t radius = static_cast<int32_t>(static_cast<int64_t>(World::s_horizonFarClipScale * World::s_farClip * 0.030000001f));

    int32_t minCol = ((col - radius) >> 4) - 2;
    int32_t minRow = ((row - radius) >> 4) - 2;
    int32_t maxCol = ((col + radius) >> 4) + 2;
    int32_t maxRow = ((radius + row) >> 4) + 2;

    if (minRow < 0) {
        minRow = 0;
    }

    if (minCol < 0) {
        minCol = 0;
    }

    if (maxCol >= 64) {
        maxCol = 63;
    }

    if (maxRow >= 64) {
        maxRow = 63;
    }

    for (int32_t r = minRow; r <= maxRow; r++) {
        for (int32_t c = minCol; c <= maxCol; c++) {
            CMapAreaLow* area = this->m_areas[64 * r + c];

            if (!area || CWorldScene::FrustumCull(&area->m_bbox) || CWorldOcclusion::QueryVolumes(&area->m_sphere)) {
                continue;
            }

            if (World::s_farClip > 300.0f && CWorldOcclusion::QueryBuffer(&area->m_bbox, 40)) {
                continue;
            }

            CWorldScene::AddHorizonChunk(area);
        }
    }

    for (uint32_t i = 0; i < this->m_mapObjDefList.Count(); i++) {
        CMapObjDef* def = this->m_mapObjDefList.m_data[i];

        if (def->m_owner->m_isGroupLoaded && !CWorldScene::FrustumCull(&def->m_bbox) && !CWorldOcclusion::QueryVolumes(&def->m_sphere)) {
            CWorldScene::AddHorizonMapObjDef(def);
        }
    }

    // Custom: the seamless neighbours' horizons (LoadNeighbors)
    if (this == &CMap::s_lowDetail) {
        for (uint32_t i = 0; i < s_neighborCount; i++) {
            s_neighbors[i].CullHorizonAreas(pos);
        }
    }
}

// VERIFY: ba76c774 manual
// OFFSET: 0x007CC310
void CMapLowDetail::Load(const char* mapPath, const char* mapName) {
    char fileName[256];
    SFileImpl* file;

    SStrPrintf(fileName, sizeof(fileName), "%s\\%s.wdl", mapPath, mapName);
    SFileOpenFile(fileName, &file);

    if (!file) {
        return;
    }

    uint32_t size = SFileGetFileSize(file, nullptr);
    this->m_data = static_cast<char*>(SMemAlloc(size, __FILE__, __LINE__, 0));
    SFileReadFile(file, this->m_data, size, nullptr, nullptr, 0);
    SFileCloseFile(file);

    uint32_t* chunk = reinterpret_cast<uint32_t*>(this->m_data + reinterpret_cast<uint32_t*>(this->m_data)[1] + 8);
    char* data = this->m_data + reinterpret_cast<uint32_t*>(this->m_data)[1] + 16;

    if (chunk[0] == 0x4D574D4F) {
        this->m_mapObjNames = data;
        uint32_t* mwid = reinterpret_cast<uint32_t*>(data + chunk[1]);
        this->m_mapObjNameOffsets = mwid + 2;
        uint32_t* modf = reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(mwid) + mwid[1] + 8);
        this->m_mapObjDefs = reinterpret_cast<SMMapObjDef*>(modf + 2);
        this->m_mapObjDefCount = modf[1] >> 6;
        data = reinterpret_cast<char*>(modf + 2) + modf[1] + 8;
    }

    this->m_areaOffsets = reinterpret_cast<uint32_t*>(data);

    uint32_t index = 0;

    for (uint32_t y = 0; y < 1024; y += 16) {
        for (uint32_t x = 0; x < 1024; x += 16) {
            if (this->m_areaOffsets[index]) {
                char* mare = this->m_data + this->m_areaOffsets[index];
                CMapAreaLow* area = CMap::AllocAreaLow();
                this->m_areas[index] = area;
                area->m_heights = reinterpret_cast<int16_t*>(mare + 8);
                uint32_t* next = reinterpret_cast<uint32_t*>(mare + reinterpret_cast<uint32_t*>(mare)[1] + 8);

                int32_t minHeight = 100000;
                int32_t maxHeight = -100000;

                for (uint32_t i = 0; i < 545; i++) {
                    int32_t height = area->m_heights[i];

                    if (height > maxHeight) {
                        maxHeight = height;
                    }

                    if (height < minHeight) {
                        minHeight = height;
                    }
                }

                area->m_index.x = x >> 4;
                area->m_index.y = y >> 4;

                // Custom: + m_shift, a seamless neighbour's place in the player's frame (zero for the map's own WDL)
                float top = 17066.666f - static_cast<float>(y) * 33.333332f + this->m_shift.x;
                area->m_topLeft.x = top;
                area->m_bbox.t.x = top;

                float left = static_cast<float>(x) * -33.333332f + 17066.666f + this->m_shift.y;
                area->m_topLeft.y = left;
                area->m_bbox.t.y = left;
                area->m_bbox.t.z = static_cast<float>(maxHeight);
                area->m_bbox.b.x = top - 533.33331f;
                area->m_bbox.b.y = left - 533.33331f;
                area->m_bbox.b.z = static_cast<float>(minHeight);

                area->m_sphere.c.x = (area->m_bbox.t.x + area->m_bbox.b.x) * 0.5f;
                area->m_sphere.c.y = (area->m_bbox.b.y + area->m_bbox.t.y) * 0.5f;
                area->m_sphere.c.z = 0.5f * (area->m_bbox.b.z + area->m_bbox.t.z);
                float dz = area->m_bbox.t.z - area->m_sphere.c.z;
                float dy = area->m_bbox.t.y - area->m_sphere.c.y;
                float dx = area->m_bbox.t.x - area->m_sphere.c.x;
                area->m_sphere.r = sqrtf(dx * dx + dy * dy + dz * dz);

                if (next[0] == 0x4D41484F) {
                    uint16_t* holes = reinterpret_cast<uint16_t*>(next + 2);
                    area->m_holes = holes;
                    area->m_indexCount = 0;

                    for (uint32_t row = 0; row < 16; row++) {
                        for (uint32_t bit = 0; bit < 16; bit++) {
                            if (!((1 << bit) & holes[row])) {
                                area->m_indexCount += 12;
                            }
                        }
                    }
                } else {
                    area->m_holes = nullptr;
                    area->m_indexCount = 3072;
                }
            }

            index++;
        }
    }

    C3Vector center(17066.666f + this->m_shift.x, 17066.666f + this->m_shift.y, 0.0f); // Custom: + m_shift
    this->m_mapObjDefList.SetCount(this->m_mapObjDefCount);

    for (uint32_t i = 0; i < this->m_mapObjDefCount; i++) {
        SMMapObjDef* def = &this->m_mapObjDefs[i];
        CMapObjDef* mapObjDef = CMap::CreateMapObjDef(this->m_mapObjNames + this->m_mapObjNameOffsets[def->m_nameId], def, &center, false);

        // Custom: a seamless neighbour's WMOs stream in (CullHorizonAreas skips them until loaded)
        if (!CMap::s_isStreamingMode && this == &CMap::s_lowDetail) {
            CMapObj* mapObj = mapObjDef->m_owner;

            if (!mapObj->m_isGroupLoaded) {
                mapObj->WaitLoad();
            }

            uint32_t groupCount = mapObj->m_groupInfoCount;

            for (uint32_t group = 0; group < groupCount; group++) {
                if (!mapObj->IsGroupLoaded(group)) {
                    mapObj->ReadGroup(group);
                    mapObj->WaitLoadGroup(group);
                }
            }
        }

        mapObjDef->m_refCount++;
        this->m_mapObjDefList.m_data[i] = mapObjDef;
    }

    // Custom: seamless continents' neighbours on the horizon
    if (this == &CMap::s_lowDetail) {
        LoadNeighbors();
    }
}

// Custom: a horizon vertex's grey from the WDL's slope and height (Kalibros's TerrainHorizon::Shade, b6b85a39), so the
// horizon reads as land once its fog no longer covers it (RenderLowDetail). WDL stores 17x17 corners, then 16x16 cell
// centers; edge corners use only their own height so neighbouring tiles agree.
static int32_t LowDetailShade(const int16_t* heights, int32_t i) {
    int32_t slope = 0;

    if (i >= 289) {
        int32_t cell = i - 289;
        int32_t p = cell + cell / 16;
        slope = heights[p] - heights[p + 18];
    } else if (i > 16 && i < 272 && i % 17 && i % 17 != 16) {
        slope = (heights[i - 18] - heights[i + 18]) / 2;
    }

    int32_t relief = std::min(std::max(slope, -48), 48);
    int32_t elevation = std::min(std::max(heights[i] / 16, -16), 50);
    return 91 + relief + elevation;
}

// VERIFY: c20afbce manual
// OFFSET: 0x007D5E70
void CMap::RenderLowDetail(CMapAreaLow* area) {
    if (static_cast<int32_t>(area->m_indexCount) <= 0) {
        return;
    }

    g_theGxDevicePtr->RsPush();
    GxRsSet(GxRs_Fog, 1);
    GxRsSet(GxRs_DepthTest, 3);

    DayNight::DNInfo* info = DayNight::GetInfo();
    GxRsSet(GxRs_FogStart, 0.0f);
    // Custom: when full-detail terrain stops short of the view distance (World::DetailFarClip, Vulkan), the horizon
    // fades into the fog out to 1.45 x the view distance instead of being all fog colour (Kalibros's b6b85a39)
    float fogEnd = World::DetailFarClip() < World::s_farClip ? World::s_farClip * 1.45f : 1.0f;
    GxRsSet(GxRs_FogEnd, fogEnd);
    CImVector color = info->m_fog.m_color;
    GxRsSet(GxRs_FogColor, *reinterpret_cast<int32_t*>(&color));
    GxRsSet(GxRs_Lighting, 0);

    if (!area->m_block) {
        CMap::s_vbbList.AcquireBlock(&area->m_block);
    }

    if (area->m_block) {
        CGxBuf* buf = area->m_block->m_buf;

        if (!buf->m_hasData || !buf->m_valid) {
            CMap::BuildLowDetailGridVertices(area, buf);
        }

        area->m_block->m_lastUsedFrame = CWorld::frameCnt;
        GxPrimVertexPtr(area->m_block->m_buf, GxVBF_PC);
    } else {
        CGxBuf* buf = g_theGxDevicePtr->BufStream(GxPoolTarget_Vertex, 16, 545);
        CMap::BuildLowDetailGridVertices(area, buf);
        GxPrimVertexPtr(buf, GxVBF_PC);
    }

    uint32_t count;

    if (!(area->m_flags & 0x1) && area->m_indexCount == 3072) {
        GxRsSet(GxRs_Culling, 0);
        CGxBuf* indexBuf = CMap::lowDetailIndexBuf;

        if (!indexBuf->m_hasData || !indexBuf->m_valid) {
            CMap::BuildLowDetailGridIndices(nullptr, 0, CMap::lowDetailIndexBuf);
            indexBuf = CMap::lowDetailIndexBuf;
        }

        g_theGxDevicePtr->PrimIndexPtr(indexBuf);
        count = 3072;
    } else {
        GxRsSet(GxRs_Culling, 0);
        CGxBuf* indexBuf = g_theGxDevicePtr->BufStream(GxPoolTarget_Index, 2, area->m_indexCount);
        CMap::BuildLowDetailGridIndices(area->m_holes, 0, indexBuf);
        g_theGxDevicePtr->PrimIndexPtr(indexBuf);

        CGxBatch batch;
        batch.m_primType = GxPrim_Triangles;
        batch.m_start = 0;
        batch.m_count = area->m_indexCount;
        batch.m_minIndex = 0;
        batch.m_maxIndex = 544;
        g_theGxDevicePtr->Draw(&batch, 1);

        GxRsSet(GxRs_Culling, 1);
        indexBuf = g_theGxDevicePtr->BufStream(GxPoolTarget_Index, 2, 3072 - area->m_indexCount);
        CMap::BuildLowDetailGridIndices(area->m_holes, 1, indexBuf);
        g_theGxDevicePtr->PrimIndexPtr(indexBuf);
        count = 3072 - area->m_indexCount;
    }

    CGxBatch batch;
    batch.m_primType = GxPrim_Triangles;
    batch.m_start = 0;
    batch.m_count = count;
    batch.m_minIndex = 0;
    batch.m_maxIndex = 544;
    g_theGxDevicePtr->Draw(&batch, 1);

    g_theGxDevicePtr->RsPop();
    g_theGxDevicePtr->m_xforms[GxXform_Tex0].Identity();
}

// VERIFY: 894a0529 manual
// OFFSET: 0x007D5150
void CMap::BuildLowDetailGridVertices(CMapAreaLow* area, CGxBuf* buf) {
    CGxVertexPC* vertex = reinterpret_cast<CGxVertexPC*>(g_theGxDevicePtr->BufLock(buf));
    uint32_t index = 0;
    float x = area->m_topLeft.x;

    for (int32_t row = 0; row < 17; row++) {
        float y = area->m_topLeft.y;

        for (int32_t col = 0; col < 17; col++) {
            vertex->p.x = x;
            vertex->p.y = y;
            // Custom: shaded (LowDetailShade) instead of white; stock's fog covered it entirely
            int32_t shade = LowDetailShade(area->m_heights, index);
            vertex->p.z = area->m_heights[index++];
            vertex->c = CImVector(static_cast<uint8_t>(shade - 8), static_cast<uint8_t>(shade + 3), static_cast<uint8_t>(shade), 0xFF);
            vertex++;
            y -= 33.333332f;
        }

        x -= 33.333332f;
    }

    x = area->m_topLeft.x - 16.666666f;

    for (int32_t row = 0; row < 16; row++) {
        float y = area->m_topLeft.y - 16.666666f;

        for (int32_t col = 0; col < 16; col++) {
            vertex->p.x = x;
            vertex->p.y = y;
            // Custom: shaded (LowDetailShade) instead of white; stock's fog covered it entirely
            int32_t shade = LowDetailShade(area->m_heights, index);
            vertex->p.z = area->m_heights[index++];
            vertex->c = CImVector(static_cast<uint8_t>(shade - 8), static_cast<uint8_t>(shade + 3), static_cast<uint8_t>(shade), 0xFF);
            vertex++;
            y -= 33.333332f;
        }

        x -= 33.333332f;
    }

    g_theGxDevicePtr->BufUnlock(buf, 0);
    buf->m_hasData = 1;
}

// VERIFY: 7d2e0b07 manual
// OFFSET: 0x007D5240
void CMap::BuildLowDetailGridIndices(uint16_t* holes, int32_t pass, CGxBuf* buf) {
    uint16_t* indices = reinterpret_cast<uint16_t*>(g_theGxDevicePtr->BufLock(buf));
    uint32_t outer = 0;
    uint32_t inner = 289;

    for (uint32_t row = 0; row < 16; row++) {
        for (int32_t col = 0; col < 16; col++) {
            if (!holes || (pass ? (holes[row] & (1 << col)) != 0 : (holes[row] & (1 << col)) == 0)) {
                *indices++ = inner;
                *indices++ = outer + 1;
                *indices++ = outer;
                *indices++ = inner;
                *indices++ = outer + 18;
                *indices++ = outer + 1;
                *indices++ = inner;
                *indices++ = outer + 17;
                *indices++ = outer + 18;
                *indices++ = inner;
                *indices++ = outer;
                *indices++ = outer + 17;
            }

            outer++;
            inner++;
        }

        outer++;
    }

    g_theGxDevicePtr->BufUnlock(buf, 0);
    buf->m_hasData = 1;
}

// VERIFY: f803b515 manual
// OFFSET: 0x007CC770
void CMapLowDetail::Unload() {
    // Custom: a seamless sea swap unloads without PurgeMaps, and a horizon vertex block points back at its area: detach
    // them first, or a reused block writes into a freed area (heap corruption; Kalibros's b6b85a39)
    this->Purge();

    for (uint32_t i = 0; i < 4096; i++) {
        if (this->m_areas[i]) {
            CMap::FreeAreaLow(this->m_areas[i]);
            this->m_areas[i] = nullptr;
        }
    }

    for (uint32_t i = 0; i < this->m_mapObjDefList.m_count; i++) {
        this->m_mapObjDefList.m_data[i]->m_refCount--;
        CMap::PurgeMapObjDef(this->m_mapObjDefList.m_data[i]);
    }

    this->m_mapObjDefList.m_count = 0;
    this->m_mapObjNames = nullptr;
    this->m_mapObjNameOffsets = nullptr;
    this->m_mapObjDefs = nullptr;
    this->m_mapObjDefCount = 0;
    this->m_areaOffsets = nullptr;

    if (this->m_data) {
        SMemFree(this->m_data, nullptr, 0, 0);
        this->m_data = nullptr;
    }

    // Custom: the seamless neighbours go with the map's own WDL (LoadNeighbors)
    if (this == &CMap::s_lowDetail) {
        for (uint32_t i = 0; i < s_neighborCount; i++) {
            s_neighbors[i].Unload();
        }

        s_neighborCount = 0;
    }
}
