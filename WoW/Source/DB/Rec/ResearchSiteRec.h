#ifndef WOW_SOURCE_DB_REC_RESEARCHSITEREC_H
#define WOW_SOURCE_DB_REC_RESEARCHSITEREC_H

#include <cstddef>
#include <cstdint>

class SFileImpl;

// Custom: a Cataclysm (4.0.6a) table the 3.3.5a client lacks, for Archaeology (WHE F-150, see Ui/Archaeology.h).
// Loaded only when a patch has it (ClientDBInitialize); in the layout DBCTool-256-bit writes, single strings.
class ResearchSiteRec {
    public:
    static const int32_t s_numColumns = 5;
    static const int32_t s_rowSize = 20;
    static const bool s_generatedID = false;

    /* 0000 */ int32_t m_id;
    /* 0004 */ int32_t m_mapID;
    /* 0008 */ int32_t m_questPOIBlobID;
    /* 000C */ const char* m_name;
    /* 0010 */ int32_t m_areaPOIIconEnum;

    ResearchSiteRec();
    ~ResearchSiteRec();
    static const char* GetFilename();
    bool Read(SFileImpl* file, const char* stringBuffer);
};

#endif
