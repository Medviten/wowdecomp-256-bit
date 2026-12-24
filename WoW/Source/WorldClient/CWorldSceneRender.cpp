#include <cfloat>
#include "CWorldSceneRender.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Gxu/GxuScene.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/Tempest/CMath.h"
#include "WoW/Source/LiquidSystem/Liquid.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/UIUtil/Cursor.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/CPortalView.h"
#include "WoW/Source/WorldClient/CWorldOcclusion.h"
#include "WoW/Source/WorldClient/DayNight.h"
#include "WoW/Source/WorldClient/DayNight__DNInfo.h"
#include "WoW/Source/WorldClient/DetailDoodad.h"
#include "WoW/Source/WorldClient/MapEntity.h"
#include "WoW/Source/WorldClient/MapObj.h"
#include "WoW/Source/WorldClient/MapObjDef.h"
#include "WoW/Source/WorldClient/MapRenderChunk.h"
#include "WoW/Source/WorldClient/MapWeather.h"
#include "WoW/Source/WorldClient/ShadowQuery.h"
#include "WoW/Source/WorldClient/SortTable.h"
#include "Engine/Source/Gx/CGxMatrixStack.h"
#include "Engine/Source/ShaderEffect/ShadowCache.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include <cmath>
#include <cstdlib>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include <cstring>
#include <string>
#include <vector>
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Storm/H/storm.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/WorldClient/CChunkLiquid.h"
#include "WoW/Source/WorldClient/LiquidEnvironment.h"
#include "WoW/Source/WorldClient/LiquidWaveManager.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"

// Custom: seamless continents (Kalibros's seamless ocean). oceanMaps lists the maps whose sea is at z 0 as
// "map[:sibling]" (empty: World\Maps\SeamlessOcean.txt, which the sea maps' patch ships, in the same format);
// the sibling is the other map of the same coordinate frame (a continent and its sea map), which the server hands
// players to in the cells it owns. On those maps:
//  - horizon water: every ADT cell within the far clip that the map has no tile for (an empty WDT slot, or outside
//    the 64 x 64 frame) is drawn as ocean with the game's ocean material (so the HD water shader too), so the sea
//    never visibly ends;
//  - invisible barrier: the player (or the vehicle they drive) cannot move into a cell that neither the map nor its
//    sibling has a tile for (SeamlessOceanBlocks, from CMovement_C::CollideRequestMove).
static CVar* OceanMapsCVar() {
    static CVar* s_maps = CVar::Register("oceanMaps", "Seamless ocean maps (sea level z 0) as map[:sibling]: horizon "
        "water where they have no tile, and no moving into cells neither map has (empty: World\\Maps\\SeamlessOcean.txt)",
        0, "", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    return s_maps;
}

// The oceanMaps list: the CVar, or the data's World\Maps\SeamlessOcean.txt (read once) when it is empty.
static const char* OceanMapsText() {
    static std::string s_file;
    static bool s_read;
    const char* text = OceanMapsCVar()->m_stringValue.m_str;

    if (text && *text) {
        return text;
    }

    if (!s_read) {
        s_read = true;
        SFileImpl* file = nullptr;

        if (SFileOpenFile("World\\Maps\\SeamlessOcean.txt", &file) && file) {
            s_file.resize(SFileGetFileSize(file, nullptr));
            uint32_t read = 0;
            SFileReadFile(file, s_file.data(), static_cast<uint32_t>(s_file.size()), &read, nullptr, 0);
            s_file.resize(read);
            SFileCloseFile(file);
        }
    }

    return s_file.c_str();
}

// True when `map` is an ocean map; sibling = its sibling map ID, or -1.
static bool OceanMapEntry(uint32_t map, int32_t* sibling) {
    const char* text = OceanMapsText();
    char* end;

    for (long id = strtol(text, &end, 10); end != text; text = end, id = strtol(text, &end, 10)) {
        long other = -1;

        if (*end == ':') {
            text = end + 1;
            other = strtol(text, &end, 10);
        }

        if (static_cast<uint32_t>(id) == map) {
            *sibling = static_cast<int32_t>(other);
            return true;
        }
    }

    return false;
}

static bool OceanMap(int32_t* sibling) {
    return OceanMapEntry(ClntObjMgrGetMapID(), sibling);
}

int32_t SeamlessOceanSibling(uint32_t map) {
    int32_t sibling = -1;
    return OceanMapEntry(map, &sibling) ? sibling : -1;
}

// Whether the sibling map's WDT has a tile in the cell (its MAIN flags, read once per sibling).
static bool SiblingHasTile(int32_t sibling, int32_t row, int32_t col) {
    static int32_t s_loaded = -2;
    static uint8_t s_tiles[4096];

    if (sibling != s_loaded) {
        s_loaded = sibling;
        memset(s_tiles, 0, sizeof(s_tiles));
        MapRec* rec = sibling >= 0 ? g_mapDB.GetRecord(sibling) : nullptr;
        char name[256];
        SFileImpl* file = nullptr;

        if (rec) {
            SStrPrintf(name, sizeof(name), "World\\Maps\\%s\\%s.wdt", rec->m_directory, rec->m_directory);
            SFileOpenFile(name, &file);
        }

        if (file) {
            std::vector<uint8_t> data(SFileGetFileSize(file, nullptr));
            SFileReadFile(file, data.data(), static_cast<uint32_t>(data.size()), nullptr, nullptr, 0);
            SFileCloseFile(file);

            for (size_t at = 0; at + 8 <= data.size();) {
                uint32_t tag = *reinterpret_cast<uint32_t*>(&data[at]);
                uint32_t size = *reinterpret_cast<uint32_t*>(&data[at + 4]);

                if (tag == 0x4D41494E && at + 8 + 4096 * 8 <= data.size()) { // 'MAIN'
                    for (int32_t i = 0; i < 4096; i++) {
                        s_tiles[i] = data[at + 8 + i * 8] & 1;
                    }
                }

                at += 8 + size;
            }
        }
    }

    return s_tiles[64 * row + col] != 0;
}

static bool OceanCellOpen(int32_t sibling, float x, float y) {
    constexpr float kTile = 1600.0f / 3.0f;
    int32_t row = static_cast<int32_t>(floorf((17066.666f - x) / kTile));
    int32_t col = static_cast<int32_t>(floorf((17066.666f - y) / kTile));

    if (row < 0 || row >= 64 || col < 0 || col >= 64) {
        return false;
    }

    return (CMap::m_areaInfo[64 * row + col].m_flags & 1) || SiblingHasTile(sibling, row, col);
}

bool SeamlessOceanBlocks(const C3Vector& from, const C3Vector& to) {
    int32_t sibling;

    // Someone already in a closed cell (a teleport) may move, so they are never stuck.
    return OceanMap(&sibling) && !OceanCellOpen(sibling, to.x, to.y) && OceanCellOpen(sibling, from.x, from.y);
}

// The empty cells' geometry in the liquid system's own vertex layout (as CChunkLiquid::BuildVertices fills it: world
// positions, wave coordinates 0.06 x position, depth coordinate), so the ocean material and the HD water shader draw
// it exactly like a tile's ocean. Rebuilt every frame from the cell list.
class OpenOceanGeomFactory : public Liquid::IGeomFactory {
    public:
    std::vector<C2Vector> m_cells; // world (x, y) of each cell's top-left corner

    void Release() override {
    }

    void Purge() override {
    }

    bool SetTransform(C44Matrix* transform) override {
        return true; // vertices are already in world space
    }

    void GetBuffers(EGxVertexBufferFormat format, CGxBuf** vertexBuf, CGxBuf** indexBuf, CGxBatch* batch) override {
        constexpr float kTile = 1600.0f / 3.0f;
        uint32_t count = static_cast<uint32_t>(this->m_cells.size());
        uint32_t stride = GxVertexSize(format);
        *vertexBuf = g_theGxDevicePtr->BufStream(GxPoolTarget_Vertex, stride, count * 4);
        *indexBuf = g_theGxDevicePtr->BufStream(GxPoolTarget_Index, 2, count * 6);
        char* data = g_theGxDevicePtr->BufLock(*vertexBuf);
        uint16_t* index = reinterpret_cast<uint16_t*>(g_theGxDevicePtr->BufLock(*indexBuf));

        DepthCoordTable* depthCoords = CMap::GetDepthCoordTable(2);
        float deep = depthCoords ? (*depthCoords)[255] : 0.0f;
        bool hasNormal = GxVertexHasAttrib(format, GxVA_Normal);
        bool hasColor = GxVertexHasAttrib(format, GxVA_Color0);
        bool hasTex0 = GxVertexHasAttrib(format, GxVA_TexCoord0);
        bool hasTex1 = GxVertexHasAttrib(format, GxVA_TexCoord1);

        for (uint32_t cell = 0; cell < count; cell++) {
            const C2Vector& corner = this->m_cells[cell];

            for (uint32_t k = 0; k < 4; k++) {
                char* v = data + (cell * 4 + k) * stride;
                C3Vector pos(corner.x - (k & 1 ? kTile : 0.0f), corner.y - (k & 2 ? kTile : 0.0f), 0.0f);
                *reinterpret_cast<C3Vector*>(v + GxVertexAttribOffset(format, GxVA_Position)) = pos;

                if (hasNormal) {
                    *reinterpret_cast<C3Vector*>(v + GxVertexAttribOffset(format, GxVA_Normal)) = C3Vector(0, 0, 1);
                }

                if (hasColor) {
                    *reinterpret_cast<uint32_t*>(v + GxVertexAttribOffset(format, GxVA_Color0)) = 0xFFFFFFFF;
                }

                if (hasTex0) {
                    *reinterpret_cast<C2Vector*>(v + GxVertexAttribOffset(format, GxVA_TexCoord0)) =
                        C2Vector(0.060000002f * pos.x, 0.060000002f * pos.y);
                }

                if (hasTex1) {
                    *reinterpret_cast<C2Vector*>(v + GxVertexAttribOffset(format, GxVA_TexCoord1)) = C2Vector(0.0f, deep);
                }
            }

            uint16_t base = static_cast<uint16_t>(cell * 4);
            *index++ = base;
            *index++ = static_cast<uint16_t>(base + 1);
            *index++ = static_cast<uint16_t>(base + 2);
            *index++ = static_cast<uint16_t>(base + 2);
            *index++ = static_cast<uint16_t>(base + 1);
            *index++ = static_cast<uint16_t>(base + 3);
        }

        g_theGxDevicePtr->BufUnlock(*vertexBuf, 0);
        g_theGxDevicePtr->BufUnlock(*indexBuf, 0);
        (*vertexBuf)->m_hasData = 1;
        (*indexBuf)->m_hasData = 1;
        batch->m_primType = GxPrim_Triangles;
        batch->m_start = 0;
        batch->m_count = count * 6;
        batch->m_minIndex = 0;
        batch->m_maxIndex = count * 4 - 1;
    }
};

// Queues the empty cells as one ocean liquid instance (like CChunkLiquid::Batch); drawn in the liquid pass.
static void RenderOpenOcean() {
    static OpenOceanGeomFactory s_factory;
    static Liquid::CInstance* s_instance;
    const C3Vector& eye = CWorldScene::s_activeWorldView;

    // Below the surface the quads would hide the sea floor from underneath; real water covers that case.
    int32_t sibling;

    if (eye.z < 0.0f || !CWorldScene::s_liquidRenderer || !(CWorld::enables & Enable_Water)
        || !CChunkLiquid::s_waveManager || !OceanMap(&sibling)) {
        return;
    }

    constexpr float kTile = 1600.0f / 3.0f;
    constexpr float kOrigin = 17066.666f;
    const int32_t reach = static_cast<int32_t>(World::s_farClip / kTile) + 1;
    const int32_t eyeRow = static_cast<int32_t>(floorf((kOrigin - eye.x) / kTile));
    const int32_t eyeCol = static_cast<int32_t>(floorf((kOrigin - eye.y) / kTile));

    // 16-bit indices: 4 vertices per cell. shortcut: far clips above ~16 km would need a 32-bit index buffer.
    if ((2 * reach + 1) * (2 * reach + 1) * 4 > 65535) {
        return;
    }

    s_factory.m_cells.clear();

    for (int32_t row = eyeRow - reach; row <= eyeRow + reach; row++) {
        for (int32_t col = eyeCol - reach; col <= eyeCol + reach; col++) {
            bool inFrame = row >= 0 && row < 64 && col >= 0 && col < 64;

            if (!inFrame || !(CMap::m_areaInfo[64 * row + col].m_flags & 1)) {
                s_factory.m_cells.push_back(C2Vector(kOrigin - row * kTile, kOrigin - col * kTile));
            }
        }
    }

    if (s_factory.m_cells.empty()) {
        return;
    }

    if (!s_instance) {
        s_instance = Liquid::CInstance::Create();
        s_instance->m_geomFactory = &s_factory;
        s_instance->m_environment = Liquid::CClientEnvironment::Create(0);
    }

    // Looked up every frame: banks and the shared wave manager are rebuilt with the world.
    s_instance->m_material = Liquid::CMaterialBank::GetMaterial(2); // LiquidType 2: ocean
    s_instance->m_settings = Liquid::CSettingsBank::GetSettings(2);
    s_instance->m_waveManager = CChunkLiquid::s_waveManager;
    CChunkLiquid::s_waveManager->PrepareRenderTransform(World::GetCamPos());
    s_instance->m_bounds.c = C3Vector(eye.x, eye.y, 0.0f);
    s_instance->m_bounds.r = World::s_farClip * 1.5f;

    if (s_instance->m_material && s_instance->m_settings) {
        CWorldScene::s_liquidRenderer->Draw(s_instance);
    }
}

// VERIFY: 78b69e1a manual
// OFFSET: 0x007D5610
void CWorldScene::RenderCollisionDebug() {
    if (!CMap::debugVertexArray.Count()) {
        return;
    }

    g_theGxDevicePtr->RsPush();
    GxRsSet(GxRs_PolygonOffset, 1.0f);

    C44Matrix matrix;
    matrix.Translate(C3Vector(-CWorldScene::s_activeWorldView.x, -CWorldScene::s_activeWorldView.y, -CWorldScene::s_activeWorldView.z));
    g_theGxDevicePtr->XformPushAndSet(GxXform_World, matrix);

    GxRsSet(GxRs_BlendingMode, 2);
    GxUpdateAlphaRef(GxRs_AlphaRef);
    GxRsSet(GxRs_Lighting, 0);
    GxRsSet(GxRs_DepthWrite, 0);
    GxRsSet(GxRs_DepthTest, 0);
    GxRsSet(GxRs_Culling, 0);

    CGxVertexPC* vertices = CMap::debugVertexArray.m_data;
    GxPrimVertexPtr(CMap::debugVertexArray.Count(), &vertices->p, sizeof(CGxVertexPC), nullptr, 0, &vertices->c, sizeof(CGxVertexPC), nullptr, 0, nullptr, 0);
    GxPrimIndexPtr(CMap::debugIndexArray.Count(), CMap::debugIndexArray.m_data);

    CGxBatch batch;
    batch.m_count = CMap::debugIndexArray.Count();
    batch.m_maxIndex = CMap::debugVertexArray.Count() - 1;
    batch.m_primType = GxPrim_Triangles;
    batch.m_start = 0;
    batch.m_minIndex = 0;
    g_theGxDevicePtr->Draw(&batch, 1);

    GxXformPop(GxXform_World);
    g_theGxDevicePtr->RsPop();
}

// VERIFY: cd492c82 manual
// OFFSET: 0x0079A870
void CWorldScene::Render(const C3Vector& cameraPos, float time) {
    if (!CWorldScene::s_viewerMapObjDef) {
        CWorldScene::ComputeExteriorSortDistances();
    }

    CWorldScene::UpdateViewerLiquid();
    g_theGxDevicePtr->RsPush();
    g_theGxDevicePtr->XformPush(GxXform_World);

    CWorldScene::s_unused_CD8774 = 0;
    CWorldScene::s_chunksRendered = 0;
    CWorldScene::nDoodadsRendered = 0;
    CWorldScene::s_unused_CD8624 = 0;
    CWorldScene::frustumStack[CWorldScene::frustumIndex].CalcPlanesFromCorners(CWorldScene::s_frustumCorners);
    CWorldScene::s_occlusionFarDepth = World::s_farClip - 33.333332f;
    CWorldScene::s_hasPendingExteriorGroups = CWorldScene::sortTable.m_pendingExteriorGroupList.Head() != nullptr;

    CGCamera* camera = CGWorldFrame::GetActiveCamera();
    CWorldScene::s_fogFovPadding = CWorld::farFog / cosf(camera->FOV() * 0.5f) - CWorld::farFog;

    World::UpdateObjectFadeouts();
    CMapRenderChunk::UpdatePools();
    CMapObj::UpdatePools();
    CDetailDoodad::UpdatePools();
    memset(CWorldScene::s_clipBufferMask, 0, sizeof(CWorldScene::s_clipBufferMask));

    for (uint32_t i = 0; i < sizeof(CWorldScene::s_clipBuffer) / sizeof(CWorldScene::s_clipBuffer[0]); i++) {
        CWorldScene::s_clipBuffer[i] = -1000000.0f;
    }

    CWorldOcclusion::ClearVolumes();
    CWorldScene::AddWorldOccluders();

    if (CWorldScene::s_viewerMapObjDef) {
        CWorldScene::s_cullPassStamp++;

        if (CWorldScene::s_viewerMovedMapObjDef) {
            CWorldScene::s_viewerMovedMapObjDef->RenderWithCallback(&CWorldScene::s_viewerMovedMapObjGroups);
            CWorldScene::s_unk_ADF570.m_rect.minX = FLT_MAX;
            CWorldScene::s_unk_ADF570.m_rect.minY = FLT_MAX;
            CWorldScene::s_unk_ADF570.m_verts = nullptr;
            CWorldScene::s_unk_ADF570.m_rect.maxX = -FLT_MAX;
            CWorldScene::s_unk_ADF570.m_vertCount = 0;
            CWorldScene::s_unk_ADF570.m_rect.maxY = -FLT_MAX;
            CWorldScene::frustumPortalView.m_verts = nullptr;
            CWorldScene::frustumPortalView.m_vertCount = 0;
            CWorldScene::s_unk_ADF570.m_maxViewDepth = -1.0f;
            CWorldScene::frustumPortalView.m_rect.minX = FLT_MAX;
            CWorldScene::frustumPortalView.m_rect.minY = FLT_MAX;
            CWorldScene::frustumPortalView.m_rect.maxX = -FLT_MAX;
            CWorldScene::frustumPortalView.m_rect.maxY = -FLT_MAX;
            CWorldScene::frustumPortalView.m_maxViewDepth = -1.0f;
            CWorldScene::s_exteriorPortalViews.SetCount(0);
            CWorldScene::s_portalViews.SetCount(0);
        }

        CWorldScene::s_viewerMapObjDef->RenderWithCallback(&CWorldScene::s_viewerMapObjGroups);

        if (CWorldScene::frustumPortalView.m_maxViewDepth < 0.0f) {
            CWorldScene::sortTable.Clear();
        } else {
            CWorldScene::s_occlusionNearDepth = CWorldScene::frustumPortalView.m_maxViewDepth + 33.333332f;
            CWorldScene::CullSortTable(&CWorldScene::frustumPortalView.m_rect);
        }

        CRect fullRect = { 0.0f, 0.0f, 1.0f, 1.0f };
        CWorldScene::CullThroughPortal(&fullRect);
    } else {
        CWorldScene::s_cullPassStamp++;
        CRect fullRect = { 0.0f, 0.0f, 1.0f, 1.0f };
        CWorldScene::s_unk_ADF570.m_rect = fullRect;
        CWorldScene::s_unk_ADF570.m_maxViewDepth = 0.0f;
        CWorldScene::s_unk_ADF570.m_vertCount = 0;
        CWorldScene::frustumPortalView.m_rect = fullRect;
        CWorldScene::frustumPortalView.m_maxViewDepth = 0.0f;
        CWorldScene::s_occlusionNearDepth = -10000.0f;
        CWorldScene::frustumPortalView.m_vertCount = 0;
        CWorldScene::CullSortTable(&CWorldScene::frustumPortalView.m_rect);
    }

    CWorldScene::CullMapObjDefGroup();
    CWorldScene::UpdateSortedModels();
    CWorldScene::sortTable.m_pendingExteriorGroupList.UnlinkAll();

    DayNight::DNInfo* info = DayNight::GetInfo();
    CImVector clearColor;

    if (!g_theGxDevicePtr->MasterEnable(GxMasterEnable_PolygonFill)) {
        clearColor.b = 0x00;
        clearColor.g = 0x00;
        clearColor.r = 0x00;
        clearColor.a = 0xFF;
    } else if (CWorldScene::s_unk_ADF570.m_maxViewDepth < 0.0f) {
        clearColor = info->m_fogInterior.m_color;
    } else if (s_liquidTypeId || (!info->m_showSky && DayNight::GetFogOverride())) {
        clearColor = info->m_fog.m_color;
    } else {
        clearColor.b = 0x00;
        clearColor.g = 0x00;
        clearColor.r = 0x00;
        clearColor.a = 0x00;
    }

    GxSceneClear(3, clearColor);
    CWorldScene::s_unk_B2EB68.Render();

    if (CWorldScene::camTargetEntity) {
        C3Vector position = C3Vector(CWorldScene::camTargetEntity->m_position.x, CWorldScene::camTargetEntity->m_position.y, CWorldScene::camTargetEntity->m_position.z + 2.0f);
        CWorldScene::BuildViewMatrices(position);
    } else {
        CWorldScene::BuildViewMatrices(CWorldScene::s_activeWorldView);
    }

    CM2Scene* scene = World::s_m2Scene;

    if (scene) {
        scene->m_flags |= 0x1;
        scene->AdvanceTime(static_cast<uint32_t>(CMath::fint_(time * 1000.0f)));
        scene->Animate(cameraPos);
        scene->m_flags &= ~0x1;
    }

    CGUnit_C::UpdateMissileTrajectoryTargeting();
    CShadowQuery::Update();
    CShaderEffect::UpdateProjMatrix();
    CWorldScene::ApplyFogState();
    CWorldScene::RenderChunks();
    RenderOpenOcean(); // Custom: seamless continents' horizon water
    CWorldScene::RenderMapObjDefGroups();
    CWorldScene::RenderHorizon();

    if (CWorldScene::s_unk_ADF570.m_maxViewDepth >= 0.0f) {
        if (CWorldScene::s_exteriorPortalViews.Count()) {
            CWorldScene::CreateInversePortalList();
            CWorldScene::RenderPortalList(&CWorldScene::s_exteriorPortalViews, 1);
        }

        if (CWorldScene::s_portalViews.Count()) {
            CWorldScene::RenderPortalList(&CWorldScene::s_portalViews, 0);
        }

        if (CWorldScene::s_interiorSkybox) {
            DayNight::SetBlendSky(0, CWorldScene::s_interiorSkybox, 0, info->m_interiorFogBlend);
            DayNight::SetBlendSky(1, nullptr, 0, 0.0f);
        }

        if (!s_liquidTypeId) {
            DayNight::RenderSky(&CWorldScene::s_unk_ADF570);
        }
    }

    CWorldScene::RenderEntitys();
    Liquid::UpdateProceduralTextures();
    CWorldScene::PrepareLiquidInstances();

    if ((CWorld::enables & 0x1000000) && CWorldScene::s_liquidRenderer) {
        CWorldScene::s_liquidRenderer->Flush(CWorldScene::s_activeWorldView, 0);
    }

    CAaBox weatherBounds;
    weatherBounds.b = C3Vector(0.0f, 0.0f, 0.0f);
    weatherBounds.t = C3Vector(0.0f, 0.0f, 0.0f);

    if (World::s_weather && World::s_weather->GetActiveEffectBounds(&weatherBounds)) {
        weatherBounds.b.x = weatherBounds.b.x + CWorldScene::s_activeWorldView.x;
        weatherBounds.b.y = weatherBounds.b.y + CWorldScene::s_activeWorldView.y;
        weatherBounds.b.z = weatherBounds.b.z + CWorldScene::s_activeWorldView.z;
        weatherBounds.t.x = CWorldScene::s_activeWorldView.x + weatherBounds.t.x;
        weatherBounds.t.y = CWorldScene::s_activeWorldView.y + weatherBounds.t.y;
        weatherBounds.t.z = CWorldScene::s_activeWorldView.z + weatherBounds.t.z;
    }

    GxXformPop(GxXform_World);
    g_theGxDevicePtr->RsPop();
    CursorReleaseItemMips();

    if (CWorld::enables & 0x200000) {
        CWorldScene::RenderCollisionDebug();
        CMap::debugVertexArray.SetCount(0);
        CMap::debugIndexArray.m_count = 0;
    }
}


// VERIFY: 827be241 manual
// OFFSET: 0x007BB670
void CWorldScene::BuildViewMatrices(const C3Vector& position) {
    C44Matrix view;
    CGxMatrixStack& viewStack = g_theGxDevicePtr->m_xforms[GxXform_View];
    view = viewStack.m_mtx[viewStack.m_level];
    C44Matrix projection;
    projection = g_theGxDevicePtr->m_projection;
    C44Matrix viewProjection = view * projection;
    C3Vector normal = TransformDirection(C3Vector(0.0f, 0.0f, 1.0f), view);
    normal.Normalize();
    C3Vector relative = position - CWorldScene::s_activeWorldView;
    C3Vector projected = relative * viewProjection;
    CShadowCache::s_cutoffPlane.x = normal.x;
    CShadowCache::s_cutoffPlane.y = normal.y;
    CShadowCache::s_cutoffPlane.z = normal.z;
    CShadowCache::s_cutoffPlane.w = -(normal.x * projected.x + normal.y * projected.y + normal.z * projected.z);
    CShadowQuery::s_cutoffHeight = position.z + 2.0f;
}
