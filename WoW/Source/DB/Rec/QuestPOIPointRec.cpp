#include "WoW/Source/DB/Rec/QuestPOIPointRec.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"

QuestPOIPointRec::QuestPOIPointRec() {
}

QuestPOIPointRec::~QuestPOIPointRec() {
}

const char* QuestPOIPointRec::GetFilename() {
    return "DBFilesClient\\QuestPOIPoint.dbc";
}

bool QuestPOIPointRec::Read(SFileImpl* file, const char* stringBuffer) {
    int32_t idRead = SFileReadFile(file, &this->m_id, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t xRead = SFileReadFile(file, &this->m_x, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t yRead = SFileReadFile(file, &this->m_y, sizeof(uint32_t), nullptr, nullptr, 0);
    int32_t questPOIBlobIDRead = SFileReadFile(file, &this->m_questPOIBlobID, sizeof(uint32_t), nullptr, nullptr, 0);

    if (!idRead
        | !xRead
        | !yRead
        | !questPOIBlobIDRead) {
        return false;
    }

    return true;
}
