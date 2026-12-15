#include "WoW/Source/DB/Rec/ResearchSiteRec.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"

ResearchSiteRec::ResearchSiteRec() {
}

ResearchSiteRec::~ResearchSiteRec() {
}

const char* ResearchSiteRec::GetFilename() {
    return "DBFilesClient\\ResearchSite.dbc";
}

bool ResearchSiteRec::Read(SFileImpl* file, const char* stringBuffer) {
    uint32_t nameOffset;

    int32_t idRead = SFileReadFile(file, &this->m_id, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t mapIDRead = SFileReadFile(file, &this->m_mapID, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t questPOIBlobIDRead = SFileReadFile(file, &this->m_questPOIBlobID, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t nameRead = SFileReadFile(file, &nameOffset, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t areaPOIIconEnumRead = SFileReadFile(file, &this->m_areaPOIIconEnum, sizeof(uint32_t), nullptr, nullptr, 0);

    if (!idRead
        | !mapIDRead
        | !questPOIBlobIDRead
        | !nameRead
        | !areaPOIIconEnumRead) {
        return false;
    }

    this->m_name = stringBuffer ? &stringBuffer[nameOffset] : "";

    return true;
}
