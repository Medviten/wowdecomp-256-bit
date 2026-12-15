// Custom: Cataclysm's archaeology Lua API (WHE F-150), see Archaeology.h. Race and artifact indices start at 1, as in
// Cataclysm. Nothing here is from the 3.3.5a client.
#include "WoW/Source/Ui/Archaeology.h"
#include <cstdint>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/FrameScript/FrameScript_Object.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"

namespace {

const int32_t s_archaeologySkill = 794;    // SkillLine.dbc, Cataclysm's id (F-150 keeps it)

// Lua's 1-based race index, or -1
int32_t BranchArg(lua_State* L, int32_t arg) {
    int32_t index = lua_isnumber(L, arg) ? static_cast<int32_t>(lua_tointeger(L, arg)) - 1 : -1;
    return index >= 0 && static_cast<uint32_t>(index) < CGArchaeology::GetNumBranches() ? index : -1;
}

// name, description, rarity, icon, spellDescription, numSockets, bgTexture: Cataclysm's artifact fields
void PushProject(lua_State* L, const ResearchProjectRec* project) {
    SpellRec spell;
    const char* spellDescription = g_spellDB.GetRecord(project->m_spellID, &spell) ? spell.m_description : "";
    lua_pushstring(L, project->m_name);
    lua_pushstring(L, project->m_description);
    lua_pushinteger(L, project->m_rarity);
    lua_pushstring(L, CGArchaeology::GetProjectIcon(project));
    lua_pushstring(L, spellDescription ? spellDescription : "");
    lua_pushinteger(L, project->m_numSockets);
    lua_pushstring(L, project->m_texture);
}

int32_t Script_GetNumArchaeologyRaces(lua_State* L) {
    lua_pushinteger(L, CGArchaeology::GetNumBranches());
    return 1;
}

// name, texture, keystone item, fragments, fragments the current project needs
int32_t Script_GetArchaeologyRaceInfo(lua_State* L) {
    int32_t index = BranchArg(L, 1);

    if (index < 0) {
        return 0;
    }

    const ResearchBranchRec* branch = CGArchaeology::GetBranch(index);
    const ResearchProjectRec* project = CGArchaeology::GetCurrentProject(index);
    lua_pushstring(L, branch->m_name);
    lua_pushstring(L, branch->m_texture);
    lua_pushinteger(L, branch->m_itemID);
    lua_pushinteger(L, CGArchaeology::GetFragments(index));
    lua_pushinteger(L, project ? project->m_requiredWeight : 0);
    return 5;
}

// The race's artifacts the player has: the ones completed and the current one
int32_t Script_GetNumArtifactsByRace(lua_State* L) {
    int32_t index = BranchArg(L, 1);
    uint32_t count = 0;

    if (index >= 0) {
        const ResearchProjectRec* current = CGArchaeology::GetCurrentProject(index);
        count = current ? 1 : 0;

        for (uint32_t i = 0; i < CGArchaeology::GetNumBranchProjects(index); i++) {
            const ResearchProjectRec* project = CGArchaeology::GetBranchProject(index, i);
            uint32_t firstTime;
            uint32_t completions;

            if (project != current && CGArchaeology::GetCompletion(project->m_id, &firstTime, &completions) && completions) {
                count++;
            }
        }
    }

    lua_pushinteger(L, count);
    return 1;
}

// The artifact fields, then firstCompletionTime, completionCount (Cataclysm's positions 8 and 9)
int32_t Script_GetArtifactInfoByRace(lua_State* L) {
    int32_t index = BranchArg(L, 1);
    int32_t artifact = lua_isnumber(L, 2) ? static_cast<int32_t>(lua_tointeger(L, 2)) - 1 : -1;
    const ResearchProjectRec* project = index >= 0 && artifact >= 0 ? CGArchaeology::GetBranchProject(index, artifact) : nullptr;

    if (!project) {
        return 0;
    }

    uint32_t firstTime;
    uint32_t count;
    CGArchaeology::GetCompletion(project->m_id, &firstTime, &count);
    PushProject(L, project);
    lua_pushinteger(L, firstTime);
    lua_pushinteger(L, count);
    return 9;
}

// Cataclysm returns the skill's name; this adds its icon, rank and maximum (Cataclysm's GetProfessionInfo)
int32_t Script_GetArchaeologyInfo(lua_State* L) {
    const SkillLineRec* skill = g_skillLineDB.GetRecord(s_archaeologySkill);

    if (!skill) {
        return 0;
    }

    const SpellIconRec* icon = g_spellIconDB.GetRecord(skill->m_spellIconID);
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    int32_t slot = player ? player->GetSkillIndex(s_archaeologySkill) : -1;
    lua_pushstring(L, skill->m_displayName);
    lua_pushstring(L, icon ? icon->m_textureFilename : "");
    lua_pushinteger(L, slot >= 0 ? player->GetSkillRank(s_archaeologySkill) : 0);
    lua_pushinteger(L, slot >= 0 ? player->GetSkillMaxRank(slot) : 0);
    return 4;
}

// SetSelectedArtifact(race [, artifact]): the race's current project, or one of its artifacts to look at
int32_t Script_SetSelectedArtifact(lua_State* L) {
    int32_t index = BranchArg(L, 1);
    CGArchaeology::s_keystones = 0;
    CGArchaeology::s_selectedBranch = index;
    CGArchaeology::s_selectedProject = nullptr;

    if (index < 0) {
        return 0;
    }

    if (lua_isnumber(L, 2)) {
        CGArchaeology::s_selectedProject = CGArchaeology::GetBranchProject(index, static_cast<uint32_t>(lua_tointeger(L, 2) - 1));
    } else {
        CGArchaeology::s_selectedProject = CGArchaeology::GetCurrentProject(index);
    }

    return 0;
}

int32_t Script_GetSelectedArtifactInfo(lua_State* L) {
    if (!CGArchaeology::s_selectedProject) {
        return 0;
    }

    PushProject(L, CGArchaeology::s_selectedProject);
    return 7;
}

// fragments, fragments the socketed keystones add, fragments needed
int32_t Script_GetArtifactProgress(lua_State* L) {
    const ResearchProjectRec* project = CGArchaeology::s_selectedProject;

    if (!project || CGArchaeology::s_selectedBranch < 0) {
        return 0;
    }

    lua_pushinteger(L, CGArchaeology::GetFragments(CGArchaeology::s_selectedBranch));
    lua_pushinteger(L, CGArchaeology::s_keystones * CGArchaeology::s_keystoneFragments);
    lua_pushinteger(L, project->m_requiredWeight);
    return 3;
}

bool CanSolve() {
    const ResearchProjectRec* project = CGArchaeology::s_selectedProject;
    int32_t index = CGArchaeology::s_selectedBranch;

    if (!project || index < 0 || CGArchaeology::GetCurrentProject(index) != project) {
        return false;
    }

    uint32_t total = CGArchaeology::GetFragments(index) + CGArchaeology::s_keystones * CGArchaeology::s_keystoneFragments;
    return total >= static_cast<uint32_t>(project->m_requiredWeight);
}

int32_t Script_CanSolveArtifact(lua_State* L) {
    lua_pushboolean(L, CanSolve());
    return 1;
}

int32_t Script_ItemAddedToArtifact(lua_State* L) {
    int32_t socket = lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tointeger(L, 1)) : 0;
    lua_pushboolean(L, socket >= 1 && static_cast<uint32_t>(socket) <= CGArchaeology::s_keystones);
    return 1;
}

int32_t Script_SocketItemToArtifact(lua_State* L) {
    const ResearchProjectRec* project = CGArchaeology::s_selectedProject;
    int32_t index = CGArchaeology::s_selectedBranch;

    if (project && index >= 0 && CGArchaeology::GetCurrentProject(index) == project
        && CGArchaeology::s_keystones < static_cast<uint32_t>(project->m_numSockets)
        && CGArchaeology::s_keystones < CGArchaeology::GetKeystones(index)) {
        CGArchaeology::s_keystones++;
    }

    return 0;
}

int32_t Script_RemoveItemFromArtifact(lua_State* L) {
    if (CGArchaeology::s_keystones) {
        CGArchaeology::s_keystones--;
    }

    return 0;
}

int32_t Script_SolveArtifact(lua_State* L) {
    if (CanSolve()) {
        CGArchaeology::Solve();
    }

    return 0;
}

int32_t Script_CloseResearch(lua_State* L) {
    CGArchaeology::s_keystones = 0;
    CGArchaeology::s_selectedBranch = -1;
    CGArchaeology::s_selectedProject = nullptr;
    return 0;
}

int32_t Script_RequestArtifactCompletionHistory(lua_State* L) {
    CGArchaeology::RequestHistory();
    return 0;
}

int32_t Script_IsArtifactCompletionHistoryAvailable(lua_State* L) {
    lua_pushboolean(L, CGArchaeology::s_historyAvailable);
    return 1;
}

// The world map's dig sites: ArchaeologyMapUpdateAll() counts the ones on the map shown
int32_t Script_ArchaeologyMapUpdateAll(lua_State* L) {
    lua_pushinteger(L, CGArchaeology::UpdateMapSites());
    return 1;
}

int32_t Script_ArcheologyGetVisibleBlobID(lua_State* L) {
    float x;
    float y;
    uint32_t finds;
    int32_t index = lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tointeger(L, 1)) - 1 : -1;
    const ResearchSiteRec* site = index >= 0 ? CGArchaeology::GetMapSite(index, &x, &y, &finds) : nullptr;

    if (!site) {
        return 0;
    }

    lua_pushinteger(L, site->m_questPOIBlobID);
    return 1;
}

// Not Cataclysm's (its dig site icons were map landmarks): name, x, y (0..1 on the map shown), finds made
int32_t Script_ArchaeologyGetDigSiteInfo(lua_State* L) {
    float x;
    float y;
    uint32_t finds;
    int32_t index = lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tointeger(L, 1)) - 1 : -1;
    const ResearchSiteRec* site = index >= 0 ? CGArchaeology::GetMapSite(index, &x, &y, &finds) : nullptr;

    if (!site) {
        return 0;
    }

    lua_pushstring(L, site->m_name);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushinteger(L, finds);
    return 4;
}

FrameScript_Method s_ScriptFunctions[] = {
    { "GetNumArchaeologyRaces", &Script_GetNumArchaeologyRaces },
    { "GetArchaeologyRaceInfo", &Script_GetArchaeologyRaceInfo },
    { "GetNumArtifactsByRace", &Script_GetNumArtifactsByRace },
    { "GetArtifactInfoByRace", &Script_GetArtifactInfoByRace },
    { "GetArchaeologyInfo", &Script_GetArchaeologyInfo },
    { "SetSelectedArtifact", &Script_SetSelectedArtifact },
    { "GetSelectedArtifactInfo", &Script_GetSelectedArtifactInfo },
    { "GetArtifactProgress", &Script_GetArtifactProgress },
    { "CanSolveArtifact", &Script_CanSolveArtifact },
    { "ItemAddedToArtifact", &Script_ItemAddedToArtifact },
    { "SocketItemToArtifact", &Script_SocketItemToArtifact },
    { "RemoveItemFromArtifact", &Script_RemoveItemFromArtifact },
    { "SolveArtifact", &Script_SolveArtifact },
    { "CloseResearch", &Script_CloseResearch },
    { "RequestArtifactCompletionHistory", &Script_RequestArtifactCompletionHistory },
    { "IsArtifactCompletionHistoryAvailable", &Script_IsArtifactCompletionHistoryAvailable },
    { "ArchaeologyMapUpdateAll", &Script_ArchaeologyMapUpdateAll },
    { "ArcheologyGetVisibleBlobID", &Script_ArcheologyGetVisibleBlobID },
    { "ArchaeologyGetDigSiteInfo", &Script_ArchaeologyGetDigSiteInfo },
};

}  // namespace

void ArchaeologyRegisterScriptFunctions() {
    for (uint32_t i = 0; i < sizeof(s_ScriptFunctions) / sizeof(s_ScriptFunctions[0]); i++) {
        FrameScript_RegisterFunction(s_ScriptFunctions[i].m_name, s_ScriptFunctions[i].m_method);
    }
}

void ArchaeologyUnregisterScriptFunctions() {
    for (uint32_t i = 0; i < sizeof(s_ScriptFunctions) / sizeof(s_ScriptFunctions[0]); i++) {
        FrameScript_UnregisterFunction(s_ScriptFunctions[i].m_name);
    }
}
