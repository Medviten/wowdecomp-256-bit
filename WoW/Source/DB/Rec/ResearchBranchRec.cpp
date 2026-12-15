#include "WoW/Source/DB/Rec/ResearchBranchRec.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"

ResearchBranchRec::ResearchBranchRec() {
}

ResearchBranchRec::~ResearchBranchRec() {
}

const char* ResearchBranchRec::GetFilename() {
    return "DBFilesClient\\ResearchBranch.dbc";
}

bool ResearchBranchRec::Read(SFileImpl* file, const char* stringBuffer) {
    uint32_t nameOffset;
    uint32_t textureOffset;

    int32_t idRead = SFileReadFile(file, &this->m_id, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t nameRead = SFileReadFile(file, &nameOffset, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t researchFieldIDRead = SFileReadFile(file, &this->m_researchFieldID, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t currencyIDRead = SFileReadFile(file, &this->m_currencyID, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t textureRead = SFileReadFile(file, &textureOffset, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t itemIDRead = SFileReadFile(file, &this->m_itemID, sizeof(uint32_t), nullptr, nullptr, 0);

    if (!idRead
        | !nameRead
        | !researchFieldIDRead
        | !currencyIDRead
        | !textureRead
        | !itemIDRead) {
        return false;
    }

    this->m_name = stringBuffer ? &stringBuffer[nameOffset] : "";
    this->m_texture = stringBuffer ? &stringBuffer[textureOffset] : "";

    return true;
}
