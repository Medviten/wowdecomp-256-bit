#ifndef WOW_SOURCE_UI_ARCHAEOLOGY_H
#define WOW_SOURCE_UI_ARCHAEOLOGY_H

#include <cstdint>
#include "WoW/Source/Net/Types.h"

// Custom: Cataclysm's Archaeology (WHE F-150). The 3.3.5a client has no research: the data is Cataclysm's research
// DBCs (ResearchBranch, ResearchProject, ResearchSite, QuestPOIPoint; loaded only when a patch has them, see
// ClientDBInitialize), the player's state comes from azerothcore-wotlk-256-bit's custom messages (Net/Types.h
// 0x527-0x52B) instead of Cataclysm's update fields, and the Lua API is Cataclysm's (Archaeology_Scripts.cpp), for
// the Blizzard_ArchaeologyUI addon and the world map's dig sites in WHE-common.

struct QuestPOIInfo;
class ResearchBranchRec;
class ResearchProjectRec;
class ResearchSiteRec;
class CDataStore;

class CGArchaeology {
    public:
    static const uint32_t s_projectSlots = 16;      // one per branch, in branch id order (the server's slots)
    static const uint32_t s_siteSlots = 16;         // 4 per continent
    static const uint32_t s_keystoneFragments = 12; // fragments a keystone stands in for

    static uint16_t s_projects[s_projectSlots];
    static uint16_t s_sites[s_siteSlots];
    static uint8_t s_finds[s_siteSlots];
    static bool s_historyAvailable;

    // The artifact page's choice: branch index, project, keystones socketed (only for the branch's current project)
    static int32_t s_selectedBranch;
    static const ResearchProjectRec* s_selectedProject;
    static uint32_t s_keystones;

    static void InitializeGame();
    static void ShutdownGame();
    static void LeaveWorld();

    static uint32_t GetNumBranches();
    static const ResearchBranchRec* GetBranch(uint32_t index);
    static uint32_t GetNumBranchProjects(uint32_t index);
    static const ResearchProjectRec* GetBranchProject(uint32_t index, uint32_t project);
    static const ResearchProjectRec* GetCurrentProject(uint32_t index);
    static uint32_t GetFragments(uint32_t index);
    static uint32_t GetKeystones(uint32_t index);
    static bool GetCompletion(int32_t projectID, uint32_t* firstTime, uint32_t* count);
    static const char* GetProjectIcon(const ResearchProjectRec* project);

    // The dig sites on the world map shown: their number, then each one's site and position on the map (0..1)
    static uint32_t UpdateMapSites();
    static const ResearchSiteRec* GetMapSite(uint32_t index, float* x, float* y, uint32_t* finds);
    // A dig site's shape as a quest POI, for CGQuestPOIFrame (questId -blobID)
    static QuestPOIInfo* GetBlobInfo(int32_t blobID);

    static void Solve();
    static void RequestHistory();
};

void ArchaeologyRegisterScriptFunctions();
void ArchaeologyUnregisterScriptFunctions();

int32_t Packet_SMSG_RESEARCH_STATE(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg);
int32_t Packet_SMSG_RESEARCH_COMPLETE(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg);
int32_t Packet_SMSG_RESEARCH_SETUP_HISTORY(void* param, NETMESSAGE msgId, uint32_t time, CDataStore* msg);

#endif
