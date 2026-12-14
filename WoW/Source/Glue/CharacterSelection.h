#ifndef WOW_SOURCE_GLUE_CHARACTERSELECTION_H
#define WOW_SOURCE_GLUE_CHARACTERSELECTION_H

#include <cstdint>
#include "WoW/Source/Object/WGUID.h"
#include "Engine/Source/Storm/H/stpl.h"
#include "WoW/Source/Glue/CharacterSelectionDisplay.h"

class CHARACTER_INFO;
class CM2Lighting;
class CM2Model;
class CSimpleModelFFX;

class CCharacterSelection {
    public:
    static CSimpleModelFFX* m_modelFrame;
    static TSGrowableArray<CharacterSelectionDisplay> s_characterList;
    static int32_t s_selectionIndex;
    static int32_t s_characterCount;
    static float s_charFacing;
    static uint32_t s_raceRestrictions[10];

    static void ClearCharacterList();
    // Custom: equips a character select model (also the Two Forms mirror)
    static void DressComponent(const CHARACTER_INFO& info, CCharacterComponent* component);
    static void EnumerateCharactersCallback(CHARACTER_INFO& info, void* param);
    static void GenericLightingCallback(CM2Model* model, CM2Lighting* lighting, void* arg);
    // Custom: the race whose glue scene a race uses (see the definition)
    static uint32_t GetBackgroundRace(uint32_t raceID);
    static CharacterSelectionDisplay* GetCharacterDisplay(uint32_t index);
    static void GuildCallback(int32_t guildID, const WOWGUID& guid, void* param, bool success);
    static int32_t Idle(const void* data, void* param);
    static void Initialize();
    static void ModelLoadedCallback(CM2Model* model, void* arg);
    static void OnHide();
    static void SetBackgroundModel(const char* modelName);
    // Custom: character select order set with the move up/down arrows (see the definitions)
    static void SaveCharacterOrder();
    static void SaveLastCharacter(uint64_t guid);
    static void SwapCharacters(int32_t first, int32_t second);
    static void ShowCharacter();
    static void Shutdown();
    static void UpdateCharacterList();
    static void UpdateCharacterName(WOWGUID guid, const char* name);
    static void UpdateCharacterInfo(WOWGUID guid, const char* name, uint8_t sexID, uint8_t skinColorID, uint8_t faceID, uint8_t hairStyleID, uint8_t hairColorID, uint8_t facialHairStyleID, uint8_t raceID);
    static void UpdateCharacterNameDeclension(WOWGUID guid);
};

extern const int32_t g_scriptSexIndex[3];

void CharSelectRegisterScriptFunctions();
void CharSelectUnregisterScriptFunctions();

#endif
