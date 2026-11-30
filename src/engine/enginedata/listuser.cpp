#include "engine/enginedata/listuser.h"
#include "engine/system/scratchpad.h"
#include "engine/enginedata/geombuffer.h"
#include "engine/zstdlib/zbasegeom.h"

// A list entry is a node reference in the low 29 bits; the three flag bits are
// copied along with it. Bit 0 marks the last entry of a chain and bit 1 marks a
// from/to skip record.
enum {
#if defined(OPENBLOOD_TARGET_PS2)
    LISTUSER_REF_MASK = 0xfffffff8,
#endif
    LISTUSER_END = 1,
    LISTUSER_FROMTO = 2
};

#if !defined(OPENBLOOD_TARGET_PS2)
static const uintptr LISTUSER_REF_MASK = ~static_cast<uintptr>(7);
#endif

#if defined(OPENBLOOD_TARGET_PS2)
enum EListUserScratchpad {
    SPR_LIST_USER = 0x70001800
};
#endif

void QuickSort(uintptr *pSortBuffer, int iLeft, int iRight);
void Merge(uintptr *pOutBuf, uintptr *pList1, unsigned int uLen1, uintptr *pList2, unsigned int uLen2);

char Str[32] = "I love u Stine Tams, RenderKing";

// 0x0014b340: CListUser::AnalyzeCatch (748 bytes)
void CListUser::AnalyzeCatch(unsigned int uLengthCol, void *pCallerNode) {
    ZBaseGeom *pCaller = static_cast<ZBaseGeom *>(pCallerNode);
    if (uLengthCol > 1) {
        QuickSort(m_pCollidedWith, 0, uLengthCol - 1);
    }
    unsigned int uListID = pCaller->m_uListID;
    unsigned int uVal = PriUnfoldList(m_pInternalListUnfold, uListID);
    unsigned int uDynLeng = uVal >> 16;
    unsigned int uStatLeng = uVal & 0xffff;
    if (uDynLeng > 1) {
        QuickSort(m_pInternalListUnfold, uStatLeng, uStatLeng + uDynLeng - 1);
    }
    unsigned int uLen1 = uStatLeng;
    uintptr *pList1 = m_pInternalListUnfold;
    uintptr *pList2 = &m_pInternalListUnfold[uStatLeng];
    Merge(m_pInternalOutBuf, pList1, uLen1, pList2, uDynLeng);
    uintptr *pOutBuf = m_pInternalOutBuf;
    unsigned int uMergedLeng = uStatLeng + uDynLeng;
    uintptr *pOutEnd = pOutBuf + uMergedLeng;
    uintptr *pCollided = m_pCollidedWith;
    while (pOutBuf < pOutEnd) {
        ZBaseGeom *pNode = reinterpret_cast<ZBaseGeom *>(*pOutBuf);
        pNode->m_lControl |= BASEGEOM_LightDirty;
        if (&m_pCollidedWith[uLengthCol] == pCollided || *pOutBuf < *pCollided) {
            DisconnectFromList(reinterpret_cast<ZBaseGeom *>(*pOutBuf)->m_uListID, pCallerNode);
            DisconnectFromList(uListID, reinterpret_cast<void *>(*pOutBuf));
            pOutBuf++;
        } else if (*pOutBuf != *pCollided) {
            pCollided++;
        } else {
            *pCollided = 0;
            pOutBuf++;
            pCollided++;
        }
        pOutEnd = m_pInternalOutBuf + uMergedLeng;
    }
    unsigned int k = 0;
    unsigned int i;
    for (i = 0; i < uLengthCol; i++) {
        uintptr uAddr = m_pCollidedWith[i];
        if (uAddr) {
            if (i != k) {
                m_pCollidedWith[k] = uAddr;
            }
            k++;
        }
    }
    unsigned int uNumNodesLeft = k;
    if (k) {
        unsigned int uLenSuccess = ConnectBatchToList(uListID, m_pCollidedWith, k);
        if (uLenSuccess < uNumNodesLeft) {
            for (unsigned int j = 0; j < uLenSuccess; j++) {
                ZBaseGeom *pNode = reinterpret_cast<ZBaseGeom *>(m_pCollidedWith[j]);
                pNode->m_lControl |= BASEGEOM_LightDirty;
                DisconnectFromList(uListID, pNode);
            }
            uNumNodesLeft = 0;
        }
    }
    for (i = 0; i < uNumNodesLeft; i++) {
        ZBaseGeom *pNode = reinterpret_cast<ZBaseGeom *>(m_pCollidedWith[i]);
        unsigned int uID = pNode->m_uListID;
        bool bConnected = ConnectToList(uID, pCallerNode);
        pNode->m_lControl |= BASEGEOM_LightDirty;
        if (!bConnected) {
            DisconnectFromList(uID, pCallerNode);
            DisconnectFromList(uListID, pNode);
        }
    }
    pCaller->m_lControl |= BASEGEOM_LightDirty;
}

// 0x0014b62c: Merge (176 bytes)
void Merge(uintptr *pOutBuf, uintptr *pList1, unsigned int uLen1, uintptr *pList2, unsigned int uLen2) {
    uintptr *pEnd1 = pList1 + uLen1;
    uintptr *pEnd2 = pList2 + uLen2;
    bool bMore1 = pEnd1 != pList1;
    bool bMore2 = pEnd2 != pList2;
    while (bMore1 && bMore2) {
        if (*pList1 <= *pList2) {
            *pOutBuf++ = *pList1++;
            bMore1 = pEnd1 != pList1;
        } else {
            *pOutBuf++ = *pList2++;
            bMore2 = pEnd2 != pList2;
        }
    }
    while (pEnd1 != pList1) {
        *pOutBuf++ = *pList1++;
    }
    while (pEnd2 != pList2) {
        *pOutBuf++ = *pList2++;
    }
}

// 0x0014b6dc: CListUser::IsNodeInList (96 bytes)
bool CListUser::IsNodeInList(unsigned int uListID, void *pNode) {
    if (IsNodeInDynamicList(uListID, pNode)) {
        return true;
    }
    return IsNodeInStaticList(uListID, pNode) != 0;
}

// 0x0014b73c: CListUser::GetCatchBuffer (16 bytes)
uintptr *CListUser::GetCatchBuffer(unsigned int *pMaxInput) {
    *pMaxInput = m_uMaxLength;
    return m_pCollidedWith;
}

// 0x0014b74c: CListUser::DisconnectFromAllMembers (272 bytes)
void CListUser::DisconnectFromAllMembers(void *pCallerNode) {
    unsigned int uListID = static_cast<ZBaseGeom *>(pCallerNode)->m_uListID;
    unsigned int uVal = PriUnfoldList(m_pInternalListUnfold, uListID);
    unsigned int uDynLeng = uVal >> 16;
    unsigned int uStatLeng = uVal & 0xffff;
    unsigned int uLen = uStatLeng + uDynLeng;
    for (unsigned int i = 0; i < uLen; i++) {
        uintptr uAddr = m_pInternalListUnfold[i];
        reinterpret_cast<ZBaseGeom *>(uAddr)->m_lControl |= BASEGEOM_LightDirty;
        DisconnectFromList(reinterpret_cast<ZBaseGeom *>(uAddr)->m_uListID, pCallerNode);
    }
    uintptr *pStaticEntry = &m_pStaticBuf[uListID];
    pStaticEntry[1] = LISTUSER_END;
    SDynBlock *pDynamicEntry = reinterpret_cast<SDynBlock *>(*pStaticEntry);
    while (pDynamicEntry) {
        SDynBlock *pDelBlock = pDynamicEntry;
        pDynamicEntry = pDynamicEntry->pNextBlock;
        DeAlloc(pDelBlock);
    }
    *pStaticEntry = 0;
    static_cast<ZBaseGeom *>(pCallerNode)->m_lControl |= BASEGEOM_LightDirty;
}

// 0x0014b85c: CListUser::NotifyAllMembers (152 bytes)
void CListUser::NotifyAllMembers(void *pCallerNode) {
    ZBaseGeom *pGeom = static_cast<ZBaseGeom *>(pCallerNode);
    unsigned int uPacked = PriUnfoldList(m_pInternalListUnfold, pGeom->m_uListID);
    unsigned int uDynLeng = uPacked >> 16;
    unsigned int uStatLeng = uPacked & 0xffff;
    unsigned int uLen = uStatLeng + uDynLeng;
    unsigned int i = 0;
    while (i < uLen) {
        ZBaseGeom *pNode = reinterpret_cast<ZBaseGeom *>(m_pInternalListUnfold[i]);
        pNode->m_lControl |= BASEGEOM_LightDirty;
        i++;
    }
    pGeom->m_lControl |= BASEGEOM_LightDirty;
}

// 0x0014b8f4: CListUser::DisconnectNodeFromNode (144 bytes)
bool CListUser::DisconnectNodeFromNode(ZBaseGeom *pNode1, ZBaseGeom *pNode2) {
    bool bDisconnected = false;
    if (pNode1->m_uListID) {
        bDisconnected = DisconnectFromList(pNode1->m_uListID, pNode2) != 0;
    }
    if (pNode2->m_uListID) {
        DisconnectFromList(pNode2->m_uListID, pNode1);
    }
    return bDisconnected;
}

// 0x0014b984: CListUser::UnfoldList (84 bytes)
uintptr *CListUser::UnfoldList(unsigned int *pListLength, unsigned int uListID) {
    uintptr *pResult = 0;
    if (uListID) {
        unsigned int uPacked = PriUnfoldList(m_pInternalListUnfold, uListID);
        pResult = m_pInternalListUnfold;
        *pListLength = (uPacked >> 16) + (uPacked & 0xffff);
    }
    return pResult;
}

// 0x0014b9d8: CListUser::DisconnectFromList (104 bytes)
bool CListUser::DisconnectFromList(unsigned int uListID, void *pNode) {
    if ((DisconnectFromDynamicList(uListID, pNode) & 1) == 0) {
        return true;
    }
    unsigned int uStatus = DisconnectFromStaticList(uListID, pNode) & 1;
    return uStatus == 0;
}

// 0x0014ba40: CListUser::PriUnfoldList (292 bytes)
unsigned int CListUser::PriUnfoldList(uintptr *pGetMembers, unsigned int uListID) {
    uintptr *pStaticEntry = &m_pStaticBuf[uListID];
    SDynBlock *pDynamicEntry = reinterpret_cast<SDynBlock *>(pStaticEntry[0]);
    uintptr *pList = pStaticEntry + 1;
    uintptr *pTmp = pGetMembers;
    unsigned int uLength = 0;
    uintptr uVal;
    unsigned int uNotDone;
    do {
        uVal = *pList;
        pList++;
        uintptr uAddr = uVal & LISTUSER_REF_MASK;
        *pTmp = uAddr;
        pTmp++;
        uLength++;
        if (uVal & LISTUSER_FROMTO) {
            for (uAddr += sizeof(ZBaseGeom); uAddr < (*pList & LISTUSER_REF_MASK); uAddr += sizeof(ZBaseGeom)) {
                pGetMembers[uLength] = uAddr;
                pTmp++;
                uLength++;
            }
        }
        uNotDone = (uVal ^ LISTUSER_END) & LISTUSER_END;
    } while (uNotDone);

    unsigned int uStatLeng = pGetMembers[0] ? uLength : 0;
    uLength = uStatLeng;
    if (pDynamicEntry) {
        uintptr *pOut = &pGetMembers[uStatLeng];
        uintptr *pDynLst = pDynamicEntry->nodes;
        while (pDynLst) {
            uLength += 3;
            *pOut = *pDynLst;
            pOut++;
            pDynLst++;
            *pOut = *pDynLst;
            pOut++;
            pDynLst++;
            *pOut = *pDynLst;
            pOut++;
            pDynLst = reinterpret_cast<uintptr *>(pDynLst[1]);
        }
        if (pOut[-1] == 0) {
            uLength--;
            if (pOut[-2] == 0) {
                uLength--;
            }
        }
    }
    uLength -= uStatLeng;
    return (uLength << 16) | uStatLeng;
}

// 0x0014bb64: CListUser::ConnectToList (44 bytes)
bool CListUser::ConnectToList(unsigned int uListID, void *pNode) {
    uintptr nodes[1];
    nodes[0] = reinterpret_cast<uintptr>(pNode);
    return ConnectBatchToList(uListID, nodes, 1) == 1;
}

// 0x0014bb90: CListUser::ConnectBatchToList (352 bytes)
unsigned int CListUser::ConnectBatchToList(unsigned int uListID, uintptr *pNodes, int iLength) {
    uintptr *pStaticEntry = &m_pStaticBuf[uListID];
    SDynBlock *pDynamicEntry = reinterpret_cast<SDynBlock *>(*pStaticEntry);
    for (;;) {
        if (!pDynamicEntry) {
            pDynamicEntry = static_cast<SDynBlock *>(Alloc());
            if (!pDynamicEntry) {
                return 0;
            }
            *pStaticEntry = reinterpret_cast<uintptr>(pDynamicEntry);
        } else {
            while (pDynamicEntry->pNextBlock) {
                pDynamicEntry = pDynamicEntry->pNextBlock;
            }
            if (!pDynamicEntry->uNode3) {
                break;
            }
            pDynamicEntry->pNextBlock = static_cast<SDynBlock *>(Alloc());
            if (!pDynamicEntry->pNextBlock) {
                return 0;
            }
            pDynamicEntry = pDynamicEntry->pNextBlock;
        }
        pDynamicEntry->uNode1 = 0;
        pDynamicEntry->uNode2 = 0;
        pDynamicEntry->uNode3 = 0;
        pDynamicEntry->pNextBlock = 0;
        break;
    }
    int iStart = pDynamicEntry->uNode2 ? 2 : (pDynamicEntry->uNode1 != 0);
    unsigned int iNumToGo = iLength;
    while (iNumToGo) {
        uintptr *pSlots = pDynamicEntry->nodes;
        for (int k = iStart; k < SDynBlock::NodeCount; k++) {
            pSlots[k] = pNodes[--iNumToGo];
            if (!iNumToGo) {
                return iLength;
            }
        }
        if (!iNumToGo) {
            return iLength;
        }
        SDynBlock *pNew = static_cast<SDynBlock *>(Alloc());
        pDynamicEntry->pNextBlock = pNew;
        pDynamicEntry = pNew;
        if (!pDynamicEntry) {
            return iLength - iNumToGo;
        }
        pDynamicEntry->uNode1 = 0;
        pDynamicEntry->uNode2 = 0;
        pDynamicEntry->uNode3 = 0;
        pDynamicEntry->pNextBlock = 0;
        iStart = 0;
    }
    return iLength;
}

// 0x0014bcf0: CListUser::TrackDownInDynamicList (324 bytes)
unsigned int CListUser::TrackDownInDynamicList(unsigned int uListID, void *pNode, bool bPermitDelete) {
    unsigned int uStatus = 1;
    uintptr *pStaticEntry = &m_pStaticBuf[uListID];
    SDynBlock *pPrevDynEntry = 0;
    SDynBlock *pDynamicEntry = reinterpret_cast<SDynBlock *>(*pStaticEntry);
    const uintptr uNode = reinterpret_cast<uintptr>(pNode);
    bool bFoundInDynList = false;
    unsigned int uOffs;
    while (!bFoundInDynList) {
        if (!pDynamicEntry) {
            goto done;
        }
        bFoundInDynList = true;
        if (pDynamicEntry->uNode1 == uNode) {
            uOffs = 0;
        } else if (pDynamicEntry->uNode2 == uNode) {
            uOffs = 1;
        } else if (pDynamicEntry->uNode3 == uNode) {
            uOffs = 2;
        } else {
            bFoundInDynList = false;
            pPrevDynEntry = pDynamicEntry;
            pDynamicEntry = pDynamicEntry->pNextBlock;
        }
    }
    if (bPermitDelete) {
        pDynamicEntry->nodes[uOffs] = 0;
        uintptr *pPrev = &pDynamicEntry->nodes[uOffs];
        uintptr *pCur;
        if (uOffs < SDynBlock::NodeCount - 1) {
            pCur = pPrev + 1;
            uOffs++;
        } else {
            pCur = reinterpret_cast<uintptr *>(pDynamicEntry->pNextBlock);
            if (pCur) {
                uOffs = 0;
                pPrevDynEntry = pDynamicEntry;
                pDynamicEntry = reinterpret_cast<SDynBlock *>(pCur);
            }
        }
        while (pCur) {
            for (int i = uOffs; i < SDynBlock::NodeCount; i++) {
                *pPrev = *pCur;
                pPrev = pCur;
                pCur++;
            }
            pCur = reinterpret_cast<uintptr *>(*pCur);
            if (!pCur) {
                break;
            }
            uOffs = 0;
            pPrevDynEntry = pDynamicEntry;
            pDynamicEntry = reinterpret_cast<SDynBlock *>(pCur);
        }
        *pPrev = 0;
        if (!pDynamicEntry->uNode1 && !pDynamicEntry->uNode2 && !pDynamicEntry->uNode3) {
            if (!pPrevDynEntry) {
                *pStaticEntry = 0;
            } else {
                pPrevDynEntry->pNextBlock = 0;
            }
            DeAlloc(pDynamicEntry);
        }
    }
    uStatus = 0;
done:
    return uStatus;
}

// 0x0014be34: CListUser::TrackDownInStaticList (184 bytes)
unsigned int CListUser::TrackDownInStaticList(unsigned int uListID, void *pNode, bool bPermitDelete) {
    uintptr *pStaticEntry = &m_pStaticBuf[uListID];
    unsigned int uStatus = 0;
    uintptr *pList = pStaticEntry + 1;
    const uintptr uNode = reinterpret_cast<uintptr>(pNode);
    bool bIsEndOfList;
    bool bIsFromTo;
    do {
        uintptr uVal = *pList;
        bIsEndOfList = (uVal & LISTUSER_END) != 0;
        bIsFromTo = (uVal & LISTUSER_FROMTO) != 0;
        uintptr uEntry = uVal & LISTUSER_REF_MASK;
        if (!bIsFromTo) {
            if (uEntry == uNode) {
                uStatus = 1;
            } else {
                pList++;
            }
        } else if (uNode < uEntry || uNode > (pList[1] & LISTUSER_REF_MASK)) {
            bIsEndOfList = (pList[1] & LISTUSER_END) != 0;
            pList += 2;
        } else {
            uStatus = 1;
        }
    } while (!bIsEndOfList && uStatus == 0);
    if (uStatus == 1 && bPermitDelete) {
        uStatus = QuickStaticDelete(uListID, pList, pNode, bIsFromTo);
    } else {
        bool bIsFound = uStatus == 0;
        uStatus = bIsFound;
    }
    return uStatus;
}

// 0x0014beec: CListUser::AddRuntimeMember (76 bytes)
unsigned int CListUser::AddRuntimeMember(void *pNode) {
    uintptr *pEntry = static_cast<uintptr *>(m_pGetDynEntryPool->Alloc());
    unsigned int uListID = 0;
    if (pEntry) {
        pEntry[1] = LISTUSER_END;
        pEntry[0] = 0;
        uListID = (reinterpret_cast<uintptr>(pEntry) - reinterpret_cast<uintptr>(m_pStaticBuf)) / sizeof(*m_pStaticBuf);
    }
    return uListID;
}

// 0x0014bf38: CListUser::RemoveRuntimeMember (108 bytes)
void CListUser::RemoveRuntimeMember(void *pNode) {
    DisconnectFromAllMembers(pNode);
    uint32 uListID = static_cast<ZBaseGeom *>(pNode)->m_uListID;
    uintptr uEntry = uListID * sizeof(*m_pStaticBuf) + reinterpret_cast<uintptr>(m_pStaticBuf);
    m_pGetDynEntryPool->DeAlloc(reinterpret_cast<void *>(uEntry));
    static_cast<ZBaseGeom *>(pNode)->m_uListID = 0;
}

// 0x0014bfa4: CListUser::ClearHoleInStaticList (36 bytes)
void CListUser::ClearHoleInStaticList(uintptr *pPtr) {
    uintptr uNext;
    do {
        uNext = pPtr[1];
        *pPtr = uNext;
        pPtr++;
    } while ((uNext & LISTUSER_END) == 0);
}

// 0x0014bfc8: CListUser::GetTotalBufferSize (24 bytes)
unsigned int CListUser::GetTotalBufferSize() {
    return m_uSizeOfStaticBuf + m_uSizeOfDynamicBuf + m_uSizeOfRuntimeBuf;
}

// 0x0014bfe0: CListUser::GetFullBuffer (8 bytes)
uintptr *CListUser::GetFullBuffer() {
    return m_pStaticBuf;
}

// 0x0014bfe8: CListUser::ConvertOffsetsToRefs (172 bytes)
void CListUser::ConvertOffsetsToRefs(const unsigned int *pRemapTable) {
    uintptr *pBuf = m_pStaticBuf + 4;
    while (pBuf < m_pStaticBuf + m_uSizeOfStaticBuf) {
        ConvertInDynamicBuf(*pBuf, pRemapTable);
        pBuf++;
        bool bIsEnd;
        do {
            uintptr uVal = *pBuf;
            bIsEnd = (uVal & LISTUSER_END) != 0;
            FixMember(pBuf, uVal, pRemapTable);
            pBuf++;
        } while (!bIsEnd);
    }
}

// 0x0014c094: CListUser::ConvertInDynamicBuf (140 bytes)
void CListUser::ConvertInDynamicBuf(uintptr uDynAddr, const unsigned int *pRemapTable) {
    uintptr *pRef = reinterpret_cast<uintptr *>(uDynAddr);
    while (pRef) {
        FixMember(pRef, *pRef, pRemapTable);
        ++pRef;
        FixMember(pRef, *pRef, pRemapTable);
        ++pRef;
        FixMember(pRef, *pRef, pRemapTable);
        // A block is three node references followed by the next block pointer.
        pRef = reinterpret_cast<uintptr *>(pRef[1]);
    }
}

// 0x0014c120: CListUser::FixMember (96 bytes)
void CListUser::FixMember(uintptr *pWriteTo, uintptr uVal, const unsigned int *pRemapTable) {
    uintptr uPtr = uVal & LISTUSER_REF_MASK;
    if (uPtr) {
        uPtr = (uPtr + 0x60) | 0x40000000;
        *pWriteTo = reinterpret_cast<uintptr>(ZBaseGeom::RefToPtr(uPtr)) | (uVal & ~LISTUSER_REF_MASK);
    }
}

#if !defined(OPENBLOOD_TARGET_PS2)
static uintptr *WidenListBuffer(const uint32 *pGenBuf) {
    if (!pGenBuf) {
        return 0;
    }
    uint32 lWords = pGenBuf[0] + pGenBuf[1] + pGenBuf[2];
    uintptr *pBuffer = new uintptr[lWords];
    for (uint32 i = 0; i < lWords; i++) {
        pBuffer[i] = pGenBuf[i];
    }
    delete[] pGenBuf;
    return pBuffer;
}
#endif

// 0x0014c180: CListUser::CListUser (340 bytes)
CListUser::CListUser(void *pGenBuf) {
#if defined(OPENBLOOD_TARGET_PS2)
    unsigned int *pBuffer = static_cast<unsigned int *>(pGenBuf);
#else
    uintptr *pBuffer = WidenListBuffer(static_cast<const uint32 *>(pGenBuf));
#endif
    if (!pBuffer) {
        m_pCollidedWith = 0;
        return;
    }
    m_pStaticBuf = pBuffer;
    m_uSizeOfStaticBuf = pBuffer[0];
    m_pGetDynEntryPool = 0;
    m_uSizeOfDynamicBuf = pBuffer[1];
    m_uSizeOfRuntimeBuf = pBuffer[2];
    m_pGetDynEntryPool = new CMemPool();
    Init(sizeof(SDynBlock), (m_uSizeOfDynamicBuf * sizeof(*m_pStaticBuf)) / sizeof(SDynBlock), m_pStaticBuf + m_uSizeOfStaticBuf + m_uSizeOfRuntimeBuf, 1);
    m_pGetDynEntryPool->Init(2 * sizeof(*m_pStaticBuf), (m_uSizeOfRuntimeBuf * sizeof(*m_pStaticBuf)) / (2 * sizeof(*m_pStaticBuf)), m_pStaticBuf + m_uSizeOfStaticBuf, 1);
    m_pDynamicBuf = static_cast<SDynBlock *>(GetPoolBase());
    m_uMaxLength = 0x200;
#if defined(OPENBLOOD_TARGET_PS2)
    m_pCollidedWith = reinterpret_cast<uintptr *>(SPR_LIST_USER);
#else
    m_pCollidedWith = new uintptr[3 * m_uMaxLength];
#endif
    for (int i = 0; i < 32; i++) {
        m_pCollidedWith[i] = Str[i];
    }
    m_pInternalListUnfold = m_pCollidedWith + m_uMaxLength;
    m_pInternalOutBuf = m_pInternalListUnfold + m_uMaxLength;
}

// 0x0014c2d4: CListUser::~CListUser (104 bytes)
CListUser::~CListUser() {
    if (m_pCollidedWith) {
        delete m_pGetDynEntryPool;
        delete m_pStaticBuf;
#if !defined(OPENBLOOD_TARGET_PS2)
        delete[] m_pCollidedWith;
#endif
    }
}

// 0x0043cfb8: CListUser::DisconnectFromDynamicList (24 bytes)
unsigned int CListUser::DisconnectFromDynamicList(unsigned int uListID, void *pNode) {
    return TrackDownInDynamicList(uListID, pNode, true);
}

// 0x0043cfd0: CListUser::IsNodeInDynamicList (36 bytes)
bool CListUser::IsNodeInDynamicList(unsigned int uListID, void *pNode) {
    const unsigned int uStatus = TrackDownInDynamicList(uListID, pNode, false);
    // Bit 0 of the track-down status is clear when the node was found.
    return (uStatus & 1) == 0;
}

// 0x0043cff4: CListUser::DisconnectFromStaticList (24 bytes)
unsigned int CListUser::DisconnectFromStaticList(unsigned int uListID, void *pNode) {
    return TrackDownInStaticList(uListID, pNode, true);
}

// 0x0043d00c: CListUser::IsNodeInStaticList (36 bytes)
bool CListUser::IsNodeInStaticList(unsigned int uListID, void *pNode) {
    return (TrackDownInStaticList(uListID, pNode, false) & 1) == 0;
}

// 0x0043d030: CListUser::QuickStaticDelete (380 bytes)
unsigned int CListUser::QuickStaticDelete(unsigned int uListID, uintptr *pListPos, void *pNode, bool bIsFromTo) {
    unsigned int uStatus = 0;
    uintptr *pStaticEntry = &m_pStaticBuf[uListID];
    const uintptr uNode = reinterpret_cast<uintptr>(pNode);
    if (!bIsFromTo) {
        if ((*pListPos & LISTUSER_END) == 0) {
            uStatus = 4;
            ClearHoleInStaticList(pListPos);
        } else if (pStaticEntry + 1 < pListPos) {
            pListPos[-1] |= LISTUSER_END;
        } else {
            *pListPos = LISTUSER_END;
        }
        return uStatus;
    }
    uintptr uFrom = pListPos[0] & LISTUSER_REF_MASK;
    uintptr uTo = pListPos[1] & LISTUSER_REF_MASK;
    uintptr uBegin;
    uintptr uEnd;
    if (uNode - uFrom >= uTo - uNode) {
        uintptr uDist = uNode - uFrom - sizeof(ZBaseGeom);
        uEnd = uTo;
        uBegin = uNode + sizeof(ZBaseGeom);
        if (uDist < 2 * sizeof(ZBaseGeom)) {
            uStatus = 2;
            pListPos[0] &= ~LISTUSER_FROMTO;
        }
        if (uDist == 0) {
            uEnd = 0;
        } else {
            pListPos[1] = (uNode - sizeof(ZBaseGeom)) | (pListPos[1] & ~LISTUSER_REF_MASK);
        }
    } else {
        uintptr uDist = uTo - uNode - sizeof(ZBaseGeom);
        uBegin = uFrom;
        uEnd = uNode - sizeof(ZBaseGeom);
        if (uDist < 2 * sizeof(ZBaseGeom)) {
            uStatus = 2;
            pListPos[0] &= ~LISTUSER_FROMTO;
        }
        pListPos[0] = (uNode + sizeof(ZBaseGeom)) | (pListPos[0] & ~LISTUSER_REF_MASK);
    }
    uintptr uCur = uBegin;
    while (uEnd >= uCur) {
        ConnectToList(uListID, reinterpret_cast<void *>(uCur));
        uCur += sizeof(ZBaseGeom);
    }
    return uStatus;
}

