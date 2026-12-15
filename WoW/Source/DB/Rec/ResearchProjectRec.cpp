#include "WoW/Source/DB/Rec/ResearchProjectRec.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"

ResearchProjectRec::ResearchProjectRec() {
}

ResearchProjectRec::~ResearchProjectRec() {
}

const char* ResearchProjectRec::GetFilename() {
    return "DBFilesClient\\ResearchProject.dbc";
}

bool ResearchProjectRec::Read(SFileImpl* file, const char* stringBuffer) {
    uint32_t nameOffset;
    uint32_t descriptionOffset;
    uint32_t textureOffset;

    int32_t idRead = SFileReadFile(file, &this->m_id, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t nameRead = SFileReadFile(file, &nameOffset, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t descriptionRead = SFileReadFile(file, &descriptionOffset, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t rarityRead = SFileReadFile(file, &this->m_rarity, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t researchBranchIDRead = SFileReadFile(file, &this->m_researchBranchID, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t spellIDRead = SFileReadFile(file, &this->m_spellID, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t numSocketsRead = SFileReadFile(file, &this->m_numSockets, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t textureRead = SFileReadFile(file, &textureOffset, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t requiredWeightRead = SFileReadFile(file, &this->m_requiredWeight, sizeof(uint32_t), nullptr, nullptr, 0);

    if (!idRead
        | !nameRead
        | !descriptionRead
        | !rarityRead
        | !researchBranchIDRead
        | !spellIDRead
        | !numSocketsRead
        | !textureRead
        | !requiredWeightRead) {
        return false;
    }

    this->m_name = stringBuffer ? &stringBuffer[nameOffset] : "";
    this->m_description = stringBuffer ? &stringBuffer[descriptionOffset] : "";
    this->m_texture = stringBuffer ? &stringBuffer[textureOffset] : "";

    return true;
}
