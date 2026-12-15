#ifndef WOW_SOURCE_DB_REC_RESEARCHBRANCHREC_H
#define WOW_SOURCE_DB_REC_RESEARCHBRANCHREC_H

#include <cstddef>
#include <cstdint>

class SFileImpl;

// Custom: a Cataclysm (4.0.6a) table the 3.3.5a client lacks, for Archaeology (WHE F-150, see Ui/Archaeology.h).
// Loaded only when a patch has it (ClientDBInitialize); in the layout DBCTool-256-bit writes, single strings.
class ResearchBranchRec {
    public:
    static const int32_t s_numColumns = 6;
    static const int32_t s_rowSize = 24;
    static const bool s_generatedID = false;

    /* 0000 */ int32_t m_id;
    /* 0004 */ const char* m_name;
    /* 0008 */ int32_t m_researchFieldID;
    /* 000C */ int32_t m_currencyID;
    /* 0010 */ const char* m_texture;
    /* 0014 */ int32_t m_itemID;

    ResearchBranchRec();
    ~ResearchBranchRec();
    static const char* GetFilename();
    bool Read(SFileImpl* file, const char* stringBuffer);
};

#endif
