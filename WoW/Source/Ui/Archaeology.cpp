// Custom: Cataclysm's Archaeology (WHE F-150), see Archaeology.h. Nothing here is from the 3.3.5a client.
#include "WoW/Source/Ui/Archaeology.h"
#include <algorithm>
#include <map>
#include <vector>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/QuestLog.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/Ui/WorldMap.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

uint16_t CGArchaeology::s_projects[CGArchaeology::s_projectSlots];
uint16_t CGArchaeology::s_sites[CGArchaeology::s_siteSlots];
uint8_t CGArchaeology::s_finds[CGArchaeology::s_siteSlots];
bool CGArchaeology::s_historyAvailable;
int32_t CGArchaeology::s_selectedBranch = -1;
const ResearchProjectRec* CGArchaeology::s_selectedProject;
uint32_t CGArchaeology::s_keystones;

namespace {

struct Completion {
    uint32_t firstTime;
    uint32_t count;
};

struct MapSite {
    const ResearchSiteRec* site;
    float x;
    float y;
    uint32_t finds;
};

// The research tables never change after ClientDBInitialize, so these are built once
std::vector<const ResearchBranchRec*> s_branches;
std::vector<std::vector<const ResearchProjectRec*>> s_branchProjects;
bool s_built;

std::map<int32_t, Completion> s_completed;
std::map<int32_t, QuestPOIInfo*> s_blobs;
MapSite s_mapSites[CGArchaeology::s_siteSlots];
uint32_t s_numMapSites;
bool s_historyRequested;

void Build() {
    if (s_built) {
        return;
    }

    s_built = true;

    for (int32_t i = 0; i < g_researchBranchDB.m_numRecords; i++) {
        s_branches.push_back(g_researchBranchDB.GetRecordByIndex(i));
    }

    std::sort(s_branches.begin(), s_branches.end(), [](const ResearchBranchRec* a, const ResearchBranchRec* b) {
        return a->m_id < b->m_id;
    });

    s_branchProjects.resize(s_branches.size());

    for (int32_t i = 0; i < g_researchProjectDB.m_numRecords; i++) {
        const ResearchProjectRec* project = g_researchProjectDB.GetRecordByIndex(i);

        for (uint32_t b = 0; b < s_branches.size(); b++) {
            if (s_branches[b]->m_id == project->m_researchBranchID) {
                s_branchProjects[b].push_back(project);
            }
        }
    }

    for (auto& projects : s_branchProjects) {
        std::sort(projects.begin(), projects.end(), [](const ResearchProjectRec* a, const ResearchProjectRec* b) {
            return a->m_id < b->m_id;
        });
    }
}

void ResetState() {
    for (uint32_t i = 0; i < CGArchaeology::s_projectSlots; i++) {
        CGArchaeology::s_projects[i] = 0;
    }

    for (uint32_t i = 0; i < CGArchaeology::s_siteSlots; i++) {
        CGArchaeology::s_sites[i] = 0;
        CGArchaeology::s_finds[i] = 0;
    }

    s_completed.clear();
    CGArchaeology::s_historyAvailable = false;
    s_historyRequested = false;
    CGArchaeology::s_selectedBranch = -1;
    CGArchaeology::s_selectedProject = nullptr;
    CGArchaeology::s_keystones = 0;
    s_numMapSites = 0;
}

uint32_t ItemCount(int32_t itemID) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();

    if (!player || itemID <= 0) {
        return 0;
    }

    return static_cast<uint32_t>(player->m_bag.GetItemTypeCount(itemID, 0));
}

}  // namespace

void CGArchaeology::InitializeGame() {
    Build();
    ResetState();
    ClientServices::SetMessageHandler(SMSG_RESEARCH_STATE, Packet_SMSG_RESEARCH_STATE, nullptr);
    ClientServices::SetMessageHandler(SMSG_RESEARCH_COMPLETE, Packet_SMSG_RESEARCH_COMPLETE, nullptr);
    ClientServices::SetMessageHandler(SMSG_RESEARCH_SETUP_HISTORY, Packet_SMSG_RESEARCH_SETUP_HISTORY, nullptr);
}

void CGArchaeology::ShutdownGame() {
    ClientServices::ClearMessageHandler(SMSG_RESEARCH_STATE);
    ClientServices::ClearMessageHandler(SMSG_RESEARCH_COMPLETE);
    ClientServices::ClearMessageHandler(SMSG_RESEARCH_SETUP_HISTORY);
}

void CGArchaeology::LeaveWorld() {
    ResetState();
}

uint32_t CGArchaeology::GetNumBranches() {
    Build();
    return static_cast<uint32_t>(s_branches.size());
}

const ResearchBranchRec* CGArchaeology::GetBranch(uint32_t index) {
    return index < CGArchaeology::GetNumBranches() ? s_branches[index] : nullptr;
}

uint32_t CGArchaeology::GetNumBranchProjects(uint32_t index) {
    return index < CGArchaeology::GetNumBranches() ? static_cast<uint32_t>(s_branchProjects[index].size()) : 0;
}

const ResearchProjectRec* CGArchaeology::GetBranchProject(uint32_t index, uint32_t project) {
    return project < CGArchaeology::GetNumBranchProjects(index) ? s_branchProjects[index][project] : nullptr;
}

const ResearchProjectRec* CGArchaeology::GetCurrentProject(uint32_t index) {
    if (index >= CGArchaeology::GetNumBranches() || index >= s_projectSlots || !s_projects[index]) {
        return nullptr;
    }

    const ResearchProjectRec* project = g_researchProjectDB.GetRecord(s_projects[index]);
    return project && project->m_researchBranchID == s_branches[index]->m_id ? project : nullptr;
}

uint32_t CGArchaeology::GetFragments(uint32_t index) {
    const ResearchBranchRec* branch = CGArchaeology::GetBranch(index);
    // 3.3.5a currencies are items in the currency bag; CurrencyTypes names each fragment currency's item
    const CurrencyTypesRec* currency = branch ? g_currencyTypesDB.GetRecord(branch->m_currencyID) : nullptr;
    return currency ? ItemCount(currency->m_itemID) : 0;
}

uint32_t CGArchaeology::GetKeystones(uint32_t index) {
    const ResearchBranchRec* branch = CGArchaeology::GetBranch(index);
    return branch ? ItemCount(branch->m_itemID) : 0;
}

bool CGArchaeology::GetCompletion(int32_t projectID, uint32_t* firstTime, uint32_t* count) {
    auto it = s_completed.find(projectID);
    *firstTime = it == s_completed.end() ? 0 : it->second.firstTime;
    *count = it == s_completed.end() ? 0 : it->second.count;
    return it != s_completed.end();
}

const char* CGArchaeology::GetProjectIcon(const ResearchProjectRec* project) {
    SpellRec spell;

    if (!project || !g_spellDB.GetRecord(project->m_spellID, &spell)) {
        return "";
    }

    const SpellIconRec* icon = g_spellIconDB.GetRecord(spell.m_spellIconID);
    return icon ? icon->m_textureFilename : "";
}

uint32_t CGArchaeology::UpdateMapSites() {
    s_numMapSites = 0;

    for (uint32_t slot = 0; slot < s_siteSlots; slot++) {
        const ResearchSiteRec* site = s_sites[slot] ? g_researchSiteDB.GetRecord(s_sites[slot]) : nullptr;
        QuestPOIInfo* info = site ? CGArchaeology::GetBlobInfo(site->m_questPOIBlobID) : nullptr;

        if (!info || !info->m_blobs.Count()) {
            continue;
        }

        // The icon goes on the shape's middle; a site off the map shown (another continent or zone) is left out
        const QuestPOIBlob& blob = info->m_blobs.m_data[0];
        C3Vector center(static_cast<float>(blob.m_centerX), static_cast<float>(blob.m_centerY), 0.0f);
        float x;
        float y;

        if (!CGWorldMap::GetWorldPosition(center, site->m_mapID, &x, &y, nullptr, true, 0) || x <= 0.0f || x >= 1.0f
            || y <= 0.0f || y >= 1.0f) {
            continue;
        }

        s_mapSites[s_numMapSites++] = { site, x, y, s_finds[slot] };
    }

    return s_numMapSites;
}

const ResearchSiteRec* CGArchaeology::GetMapSite(uint32_t index, float* x, float* y, uint32_t* finds) {
    if (index >= s_numMapSites) {
        return nullptr;
    }

    *x = s_mapSites[index].x;
    *y = s_mapSites[index].y;
    *finds = s_mapSites[index].finds;
    return s_mapSites[index].site;
}

QuestPOIInfo* CGArchaeology::GetBlobInfo(int32_t blobID) {
    auto it = s_blobs.find(blobID);

    if (it != s_blobs.end()) {
        return it->second;
    }

    const ResearchSiteRec* site = nullptr;

    for (int32_t i = 0; i < g_researchSiteDB.m_numRecords && !site; i++) {
        if (g_researchSiteDB.GetRecordByIndex(i)->m_questPOIBlobID == blobID) {
            site = g_researchSiteDB.GetRecordByIndex(i);
        }
    }

    if (!site) {
        return nullptr;
    }

    // Kept for the session, as CGQuestLog keeps its quests' POIs: the frames hold on to it while drawn
    QuestPOIInfo* info = new QuestPOIInfo();
    info->m_questId = -blobID;
    info->m_iconMapId = site->m_mapID;
    QuestPOIBlob* blob = info->m_blobs.New();
    blob->m_blobId = blobID;
    blob->m_mapId = site->m_mapID;
    int64_t sumX = 0;
    int64_t sumY = 0;

    // The shapes are 12 points, as many as CGQuestPOIFrame's smoothing spline takes
    for (int32_t i = 0; i < g_questPOIPointDB.m_numRecords && blob->m_points.Count() < 12; i++) {
        const QuestPOIPointRec* rec = g_questPOIPointDB.GetRecordByIndex(i);

        if (rec->m_questPOIBlobID == blobID) {
            QuestPOIPoint* point = blob->m_points.New();
            point->m_x = rec->m_x;
            point->m_y = rec->m_y;
            sumX += rec->m_x;
            sumY += rec->m_y;
        }
    }

    if (blob->m_points.Count()) {
        blob->m_centerX = static_cast<int32_t>(sumX / blob->m_points.Count());
        blob->m_centerY = static_cast<int32_t>(sumY / blob->m_points.Count());
        info->m_iconX = blob->m_centerX;
        info->m_iconY = blob->m_centerY;
    }

    s_blobs[blobID] = info;
    return info;
}

void CGArchaeology::Solve() {
    const ResearchProjectRec* project = s_selectedProject;

    if (!project || s_selectedBranch < 0 || CGArchaeology::GetCurrentProject(s_selectedBranch) != project
        || !ClientServices::s_currentConnection) {
        return;
    }

    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_RESEARCH_SOLVE));
    msg.Put(static_cast<uint32_t>(project->m_id));
    msg.Put(static_cast<uint32_t>(s_keystones));
    msg.Finalize();
    ClientServices::Send2(&msg);
    s_keystones = 0;
}

void CGArchaeology::RequestHistory() {
    if (!ClientServices::s_currentConnection) {
        return;
    }

    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_REQUEST_RESEARCH_HISTORY));
    msg.Finalize();
    ClientServices::Send2(&msg);
}

int32_t Packet_SMSG_RESEARCH_STATE(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg) {
    const uint32_t size = CGArchaeology::s_projectSlots * 2 + CGArchaeology::s_siteSlots * 3;

    if (msg->m_read > msg->m_size || msg->m_size - msg->m_read != size) {
        return 0;
    }

    for (uint32_t i = 0; i < CGArchaeology::s_projectSlots; i++) {
        msg->Get(CGArchaeology::s_projects[i]);
    }

    for (uint32_t i = 0; i < CGArchaeology::s_siteSlots; i++) {
        msg->Get(CGArchaeology::s_sites[i]);
    }

    for (uint32_t i = 0; i < CGArchaeology::s_siteSlots; i++) {
        msg->Get(CGArchaeology::s_finds[i]);
    }

    // A solved or replaced project takes its socketed keystones with it
    if (CGArchaeology::s_selectedBranch >= 0
        && CGArchaeology::GetCurrentProject(CGArchaeology::s_selectedBranch) != CGArchaeology::s_selectedProject) {
        CGArchaeology::s_keystones = 0;
    }

    // Cataclysm's server sent the history at login; this one waits to be asked, so ask with the first state
    if (!s_historyRequested) {
        s_historyRequested = true;
        CGArchaeology::RequestHistory();
    }

    FrameScript_SignalEvent(SCRIPT_EVENT_ARTIFACT_UPDATE, nullptr);
    FrameScript_SignalEvent(SCRIPT_EVENT_ARTIFACT_DIG_SITE_UPDATED, nullptr);
    return 1;
}

int32_t Packet_SMSG_RESEARCH_COMPLETE(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg) {
    if (msg->m_read > msg->m_size || msg->m_size - msg->m_read != 12) {
        return 0;
    }

    uint32_t project;
    Completion completion;
    msg->Get(project);
    msg->Get(completion.firstTime);
    msg->Get(completion.count);
    s_completed[static_cast<int32_t>(project)] = completion;

    const ResearchProjectRec* rec = g_researchProjectDB.GetRecord(static_cast<int32_t>(project));
    FrameScript_SignalEvent(SCRIPT_EVENT_ARTIFACT_COMPLETE, "%s", rec ? rec->m_name : "");
    return 1;
}

int32_t Packet_SMSG_RESEARCH_SETUP_HISTORY(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg) {
    uint32_t count;

    if (msg->m_read > msg->m_size || msg->m_size - msg->m_read < 4) {
        return 0;
    }

    msg->Get(count);

    if (msg->m_size - msg->m_read != count * 12) {
        return 0;
    }

    s_completed.clear();

    for (uint32_t i = 0; i < count; i++) {
        uint32_t project;
        Completion completion;
        msg->Get(project);
        msg->Get(completion.firstTime);
        msg->Get(completion.count);
        s_completed[static_cast<int32_t>(project)] = completion;
    }

    CGArchaeology::s_historyAvailable = true;
    FrameScript_SignalEvent(SCRIPT_EVENT_ARTIFACT_HISTORY_READY, nullptr);
    return 1;
}
