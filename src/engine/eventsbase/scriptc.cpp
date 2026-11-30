#include "openblood/include_asm.h"
#include "engine/system/debugbreak.h"
#include "engine/geomsextend/zfactoryproducer.h"
#include "engine/eventsbase/scriptc.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/enginedata/eventbuffer.h"
#include "engine/system/offsetalloc.h"
#include "engine/serializerlib/serializerstream.h"
#include "engine/zstdlib/ccom.h"
#include "engine/zstdlib/zscriptc.h"
#include "engine/globals/globals.h"
#include "engine/system/sysinterface.h"
#include "openblood/crt.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/ScriptInterfaces/zscevent.h"
#include "openblood/replaceable.h"

typedef std::map<zstring, const char *, std::less<zstring>, std::allocator<std::pair<const zstring, const char *> > >
    ScriptStringMap;
OBM_STATIC ScriptStringMap *s_pStringMap = 0;

#if !defined(NON_MATCHING)
typedef ScriptStringMap::value_type ScriptStringPair;
typedef std::_Rb_tree_node<ScriptStringPair> ScriptStringNode;
typedef ScriptStringMap::_Rep_type ScriptStringTree;
typedef SaveTableMap::value_type SaveTablePair;
typedef std::_Rb_tree_node<SaveTablePair> SaveTableNode;
typedef SaveTableMap::_Rep_type SaveTableTree;

template <> void std::allocator<ScriptStringNode>::deallocate(ScriptStringNode *, unsigned int);
template <> void ScriptStringTree::clear();
template <> void ScriptStringTree::_M_erase(ScriptStringNode *);

template ScriptStringNode *ScriptStringTree::_M_lower_bound(const zstring &) const;
template ScriptStringTree::iterator ScriptStringTree::insert_unique(ScriptStringTree::iterator, const ScriptStringPair &);
template std::pair<ScriptStringTree::iterator, bool> ScriptStringTree::insert_unique(const ScriptStringPair &);
template ScriptStringTree::iterator ScriptStringTree::_M_insert(std::_Rb_tree_node_base *, std::_Rb_tree_node_base *,
    const ScriptStringPair &, std::_Rb_tree_node_base *);
template void SaveTableTree::_M_erase(SaveTableNode *);
#endif
OBM_STATIC bool s_bLoading = false;
extern "C" int GetMessageBodySize(ZMSG msg);
#if !defined(OPENBLOOD_TARGET_PS2)
extern "C" int GetNativeMessageBodySize(ZMSG msg);
void ScriptDeliverMessage(void (*pProcessMessage)(ScriptState *, ZMSG, void *), ScriptState *pSS, ZMSG msg, void *pData);
#endif
extern ZOffsetAlloc *g_pMessageAllocator;
#if defined(OPENBLOOD_TARGET_PS2)
extern SCRIPTCREATOR **ScriptsPtr;
#endif

template <class T, class T0, class T1, class T2, class T3>
T *znew_placement(void *pMemory, T0 p0, T1 p1, T2 p2, T3 p3);

char *g_szActorFilter = "";
static SaveTableVector *g_pSaveTable;
static SaveTableMap *g_pSavedPointersMap;
OBM_STATIC ZScheduledScript *g_pZSC;
OBM_STATIC REF s_CurrentRootScriptCRef;

char *g_szScriptFlightRecorderFile = "scriptflightrecorder.csv";

ZMessageResolver ZScriptC::m_msgEnterCamera("CAM_ENTERCAMERA");

ZROUTCLASSINFO ZGEOM_ScriptC_ClassInfo("ZGEOM_ScriptC", sizeof(ZScriptC), 0, "ScriptC", "ZGEOM", 0, ZEventBase::ROUTCASE_FrameUpdate | ZEventBase::ROUTCASE_Command | ZEventBase::ROUTCASE_ScheduleUpdate | 0x200, 0);
ZFactoryProducer<ZScriptC> ZScriptC_Producer("ZGEOM_ScriptC", ZGEOM_ScriptC_ClassInfo);
ZFactoryProducer<ZScriptC> ZScriptC_Producer2("ScriptC", ZGEOM_ScriptC_ClassInfo);

// 0x001fb358: ForkStateFree (92 bytes)
float ForkStateFree(ScriptState *pSS) {
    LocalVarEntry *pVariables = pSS->m_pVariables;
    LocalVarEntry *pPrevVariables = pVariables->m_pPrevVariables;
    ScriptEngine::Free(pVariables->m_pNextVariables);
    ScriptEngine::Free(pVariables);
    pPrevVariables->m_pNextVariables = 0;
    pSS->m_pVariables = pPrevVariables;
    return -3.0f;
}

// 0x001fb3b4: ZScriptC::GetName (12 bytes)
void ZScriptC::GetName(ZRTString &name) {
    ZDebugBreak();
}

// 0x001fb3c0: ZScriptC::SetName (668 bytes)
void ZScriptC::SetName(const ZRTString &name) {
    const char *pDll = CComRead(g_pEngineData->GetSceneCom(), "ScriptCModule");
    if (!pDll) {
        return;
    }
    MYSTR scripts;
    char *szScriptPath;
    if (g_pSysInterface->GetOption("OverrideScriptPath", &szScriptPath)) {
        scripts += szScriptPath;
        scripts += "/";
        scripts += pDll;
    } else {
        scripts = g_pSysInterface->ProjectPath() + "scriptcs/_gamerelease/" + pDll;
    }
    char *Data;
    float fDisableScripts = 0.0f;
    if (g_pSysInterface->GetOption("DisableScripts", &Data)) {
        fDisableScripts = atof(Data);
    }
    if (fDisableScripts == 0.0f) {
        bool bAttached = ScriptEngine::AttachSceneScripts(scripts + ".ps2");
        if (!bAttached) {
            ZDebugBreak();
            return;
        }
        m_pScriptCreator = FindScript(name);
    } else {
        m_pScriptCreator = 0;
    }
}

// 0x001fb65c: ZScriptC::NukeAndRestart (12 bytes)
void ZScriptC::NukeAndRestart() {
    s_pStringMap = 0;
}

char *g_pZScriptCDataBlock = 0;

// 0x001fb668: ZScriptC::PostLoad (2540 bytes)
OBM_FN bool ZScriptC::PostLoad(ISerializerStream &stream) {
    if (m_pScriptCreator) {
        const bool bSaveGame = g_pEngineData->m_LoadingGame;
        if (stream.IsSavedGame()) {
            LoadSaveGame(stream);
        } else {
            if (!s_pStringMap) {
                s_pStringMap = new ScriptStringMap;
            }
            s_bLoading = true;
            const SCRIPTCREATOR *pScriptCreator = m_pScriptCreator;
            if (pScriptCreator) {
                if (!bSaveGame) {
                    m_pInitialScriptStateInfo = CreateScript(pScriptCreator);
                }
                if (pScriptCreator->m_pImports) {
                    int sz = 0;
                    int largest = 0;
                    int maxsz;
                    char *pDataBlock;
                    for (const SCRIPTIMPORT *c = pScriptCreator->m_pImports; c->m_SIT != SIT_END; c++) {
                        const int l = c->m_lAmount;
                        switch (c->m_SIT) {
                        case SIT_BYTE:
                            sz += l;
                            break;
                        case SIT_SHORT:
                            sz += l * sizeof(int16);
                            break;
                        case SIT_LONG:
                        case SIT_FLOAT:
#if defined(OPENBLOOD_TARGET_PS2)
                        case SIT_STRING:
#endif
                        case SIT_REF:
                            sz += c->m_lAmount * sizeof(int32);
                            break;
#if !defined(OPENBLOOD_TARGET_PS2)
                        case SIT_STRING:
                            sz += c->m_lAmount * sizeof(const char *);
                            break;
#endif
                        default:
                            ZDebugBreak();
                            break;
                        }
                        if (largest < l) {
                            largest = l;
                        }
                    }
                    maxsz = sz;
                    if (!bSaveGame) {
                        pDataBlock = static_cast<char *>(__builtin_alloca(sz));
                    }
                    sz = 0;
                    int32 tmp[largest];
                    for (const SCRIPTIMPORT *c = pScriptCreator->m_pImports; c->m_SIT != SIT_END; c++) {
                        switch (c->m_SIT) {
                        case SIT_BYTE: {
                            stream.ExchangeArray(ZToken::Void, tmp, c->m_lAmount);
                            if (bSaveGame) {
                                break;
                            }
                            int8 *t = static_cast<int8 *>(pDataBlock + sz);
                            for (uint32 i = 0; i < c->m_lAmount; i++) {
                                t[i] = tmp[i];
                            }
                            sz += c->m_lAmount;
                            break;
                        }
                        case SIT_SHORT: {
                            stream.ExchangeArray(ZToken::Void, tmp, c->m_lAmount);
                            if (bSaveGame) {
                                break;
                            }
                            int16 *t = reinterpret_cast<int16 *>(pDataBlock + sz);
                            for (uint32 i = 0; i < c->m_lAmount; i++) {
                                t[i] = tmp[i];
                            }
                            sz += c->m_lAmount * sizeof(int16);
                            break;
                        }
                        case SIT_FLOAT:
                            stream.ExchangeArray(ZToken::Void, reinterpret_cast<float *>(tmp), c->m_lAmount);
                            if (bSaveGame) {
                                break;
                            }
                            memcpy(pDataBlock + sz, tmp, c->m_lAmount * sizeof(int32));
                            sz += c->m_lAmount * sizeof(int32);
                            break;
                        case SIT_STRING: {
#if defined(OPENBLOOD_TARGET_PS2)
                            const char **pStrings = reinterpret_cast<const char **>(tmp);
#else
                            const char *pStrings[largest];
#endif
                            stream.ExchangeArray(ZToken::Void, pStrings, c->m_lAmount);
                            if (bSaveGame || !m_pInitialScriptStateInfo) {
                                break;
                            }
                            for (uint32 i = 0; i < c->m_lAmount; i++) {
                                zstring s = pStrings[i];
                                if (!(*s_pStringMap)[s]) {
                                    char *pString = static_cast<char *>(ScriptEngine::Alloc(strlen(pStrings[i]) + 1));
                                    strcpy(pString, pStrings[i]);
                                    (*s_pStringMap)[s] = pString;
                                }
                                pStrings[i] = (*s_pStringMap)[s];
                            }
                            memcpy(pDataBlock + sz, pStrings, c->m_lAmount * sizeof(*pStrings));
                            sz += c->m_lAmount * sizeof(*pStrings);
                            break;
                        }
                        case SIT_LONG:
                            stream.ExchangeArray(ZToken::Void, tmp, c->m_lAmount);
                            if (bSaveGame) {
                                break;
                            }
                            memcpy(pDataBlock + sz, tmp, c->m_lAmount * sizeof(int32));
                            sz += c->m_lAmount * sizeof(int32);
                            break;
                        case SIT_REF: {
                            uint8 *pReferenceBytes;
                            if (!bSaveGame) {
                                pReferenceBytes = reinterpret_cast<uint8 *>(pDataBlock + sz);
                            }
                            for (uint32 i = c->m_lAmount; i--;) {
                                const char *id;
                                stream.Exchange(ZToken::Void, id);
                                if (!bSaveGame) {
                                    pReferenceBytes[0] = g_pEngineData->GetREFByName(id);
                                    pReferenceBytes[1] = g_pEngineData->GetREFByName(id) >> 8;
                                    pReferenceBytes[2] = g_pEngineData->GetREFByName(id) >> 16;
                                    pReferenceBytes[3] = g_pEngineData->GetREFByName(id) >> 24;
                                    pReferenceBytes += sizeof(int32);
                                }
                            }
                            sz += c->m_lAmount * sizeof(int32);
                            break;
                        }
                        default:
                            ZDebugBreak();
                            break;
                        }
                    }
                    if (maxsz < sz) {
                        ZDebugBreak();
                    }
                    if ((!bSaveGame && stristr(g_pEngineData->GetSceneName(), "M00_MAIN")) || stristr(g_pEngineData->GetSceneName(), "Respawn")) {
                        m_pStoredDataBlock = new char[sz];
                        memcpy(m_pStoredDataBlock, pDataBlock, sz);
                    } else {
                        m_pStoredDataBlock = 0;
                    }
                    if (!bSaveGame && m_pInitialScriptStateInfo) {
                        g_pZScriptCDataBlock = pDataBlock;
                        ScriptState *pSS = m_pInitialScriptStateInfo->m_pRootScriptState;
                        pScriptCreator->Imports(pSS);
                        pScriptCreator->UnpackResources(pSS);
                    }
                }
            }
        }
    }
    if (!stream.IsSavedGame() && stream.IsTagged()) {
        stream.Skip();
    }
    return true;
}

// 0x001fc054: ZScriptC::GetNrThreads (84 bytes)
int ZScriptC::GetNrThreads() {
    int lThreads = 0;
    ZScheduledEvent *pFirst = m_pScheduleEvent;
    ZScheduledEvent *pThread = pFirst;
    while (pThread) {
        pThread = pThread->GetNextThread();
        lThreads++;
        if (pFirst == pThread) {
            break;
        }
    }
    return lThreads;
}

// 0x001fc0a8: ZScriptC::IsValidThread (104 bytes)
// The scheduled threads form a ring, so the walk ends either when it returns
// to the first thread or when the list runs out; neither means a valid thread.
bool ZScriptC::IsValidThread(ScriptState *pScriptState) {
    ZScheduledEvent *pFirst = m_pScheduleEvent;
    ZScheduledEvent *pThread = pFirst;
    while (pThread) {
        if (static_cast<ScriptStateInfo *>(pFirst->m_pStoredStack)->m_pRootScriptState == pScriptState) {
            return true;
        }
        pThread = pThread->GetNextThread();
        if (pFirst == pThread) {
            return false;
        }
    }
    return false;
}

// 0x001fc110: ZScriptC::PreLoad (8 bytes)
void ZScriptC::PreLoad(ISerializerStream &stream) {}

// 0x001fc118: ZScriptC::ZScriptC (56 bytes)
ZScriptC::ZScriptC() : m_pScriptCreator(0), m_pStoredDataBlock(0) {}

// 0x001fc150: ZScriptC::~ZScriptC (160 bytes)
ZScriptC::~ZScriptC() {
    ZScheduledEvent *pFirst = m_pScheduleEvent;
    ZScheduledEvent *pThread = pFirst;
    while (pThread) {
        FreeThread(static_cast<ScriptStateInfo *>(pThread->m_pStoredStack));
        pThread = pThread->GetNextThread();
        if (pThread == pFirst) {
            break;
        }
    }
    ScriptEngine::DetachSceneScripts();
    if (m_pStoredDataBlock) {
        delete[] m_pStoredDataBlock;
    }
}

// 0x001fc2a0: ZScriptC::Init2 (236 bytes)
void ZScriptC::Init2() {
    if (s_pStringMap) {
        delete s_pStringMap;
        s_pStringMap = 0;
    }
    if (g_pEngineData->m_LoadingGame) {
        DeactivateFrameUpdate();
        return;
    }
    if (m_pInitialScriptStateInfo) {
        m_pScheduleEvent->m_pStoredStack = m_pInitialScriptStateInfo;
        m_pInitialScriptStateInfo->m_pRootScriptState->m_pThreadInfo = static_cast<ZScheduledScript *>(m_pScheduleEvent);
    } else {
        DeactivateFrameUpdate();
        DeactivateScheduleUpdate();
        m_lRoutCases &= ~ROUTCASE_Command;
        Remove();
    }
}

// 0x001fc38c: ZScriptC::FrameUpdate (48 bytes)
void ZScriptC::FrameUpdate() {
    SchedUpdate();
    DeactivateFrameUpdate();
}

// 0x001fc3bc: ZScriptC::SchedUpdate (1344 bytes)
OBM_FN void ZScriptC::SchedUpdate() {
    ScriptStateInfo *pScriptStateInfo = static_cast<ScriptStateInfo *>(m_pScheduleEvent->m_pStoredStack);
    if (!pScriptStateInfo) {
        DeactivateScheduleUpdate();
        m_lRoutCases &= ~ROUTCASE_Command;
        Remove();
        return;
    }
    s_CurrentRootScriptCRef = GetRef();
    ScriptEngine::SetRunningThread(pScriptStateInfo->m_pRootScriptState);
    ScriptState *pSS = pScriptStateInfo->m_pCurrentScriptState;
    g_lCurrentScriptMaxTime = g_pSysInterface->TimeStampCounter(0, 0);
    bool bRunningAlienAsync = false;
    for (;;) {
        if (!pSS || !pSS->m_pVariables) {
            break;
        }
        float fStoredNextRun = 0.0f;
        const FUNCTIONCONTROLLER *pFC;
        AsyncCall_Struct *pACS;
        float fRes;
        if (pSS->m_Flags & SSF_ALIENCALL) {
            for (ScriptState *pASS = pScriptStateInfo->m_pRootScriptState; pASS; pASS = pASS->m_pAlienCall) {
                if (pASS->m_Flags & SSF_INASYNC) {
                    continue;
                }
                pACS = (pASS->m_Flags & (SSF_DEFER_ASYNC | SSF_BLOCKS_ASYNC)) ? 0 : pASS->m_pAsyncCall;
                if (pACS) {
                    pSS = pASS;
                    bRunningAlienAsync = true;
                    goto RunAsyncCall;
                }
            }
        }
        for (;;) {
            pACS = (pSS->m_Flags & (SSF_DEFER_ASYNC | SSF_BLOCKS_ASYNC)) ? 0 : pSS->m_pAsyncCall;
            if (pACS) {
                break;
            }
            if (!bRunningAlienAsync) {
                break;
            }
            bRunningAlienAsync = false;
            pSS = pScriptStateInfo->m_pCurrentScriptState;
        }
        if (pACS) {
        RunAsyncCall:
            fStoredNextRun = pACS->m_fStoredNextRun;
            pFC = pACS->m_pLVE->m_pFunctionController;
            pSS->m_Flags |= SSF_INASYNC;
        } else {
            if (!(pSS->m_Flags & SSF_MESSAGECUE)) {
                MessageCue *pCue = pSS->m_pMessageCue;
                if (pCue) {
                    if (!(pSS->m_Flags & SSF_NOMESSAGES)) {
                        Command(pCue->msg, pCue + 1);
                    }
                    pSS->m_pMessageCue = pCue->m_pNext;
                    if (pSS->m_pMessageCue) {
                        pSS->m_pMessageCue->m_pLast = pCue->m_pLast;
                    }
                    ScriptEngine::Free(pCue);
                    int lNumMessages = (pSS->m_Flags & SSF_MESSAGECOUNT) >> SSF_MESSAGECOUNT_SHIFT;
                    lNumMessages--;
                    pSS->m_Flags = (pSS->m_Flags & ~SSF_MESSAGECOUNT) | (lNumMessages << SSF_MESSAGECOUNT_SHIFT);
                    goto Timeout;
                }
            }
            if (!pSS->m_pVariables->m_pFunctionController) {
                ScriptEngine::Free(pSS->m_pVariables);
                uint32 lSize = pSS->m_pStateController->m_pRun->m_lInputSize;
                lSize = lSize < sizeof(LocalVarEntry) ? sizeof(LocalVarEntry) : lSize;
                pSS->m_pVariables = static_cast<LocalVarEntry *>(ScriptEngine::Alloc(lSize));
                if (!pSS->m_pVariables) {
                    return;
                }
                pSS->m_pVariables->m_pFunctionController = pSS->m_pStateController->m_pRun;
                if (!pSS->m_pVariables->m_pFunctionController) {
                    ZDebugBreak();
                }
                pSS->m_pVariables->m_lFunctionIndex = 0;
                pSS->m_pVariables->m_lExitFunctionIndex = -1;
            }
            pFC = pSS->m_pVariables->m_pFunctionController;
        }
        fRes = pFC->m_pEntryPoint(pSS);
        pSS->m_Flags &= ~SSF_FORCE_TIMEOUT;
        if (!bRunningAlienAsync && (pSS->m_Flags & SSF_ALIENCALL)) {
            if (pSS->m_pAlienCall) {
                pSS = pSS->m_pAlienCall;
            }
            if (!pSS->m_pVariables->m_pFunctionController) {
                ScriptState *pAlienCall = pSS;
                pSS = pScriptStateInfo->m_pRootScriptState;
                while (pSS->m_pAlienCall != pAlienCall) {
                    pSS = pSS->m_pAlienCall;
                }
                if (pSS == pScriptStateInfo->m_pRootScriptState) {
                    pSS->m_Flags &= ~SSF_ALIENCALL;
                }
                if (pAlienCall->m_Flags & SSF_ALIENASYNC) {
                    pSS->m_Flags &= ~SSF_ALIENASYNC;
                    pACS = pSS->m_pAsyncCall;
                    pAlienCall->m_pVariables->m_pPrevVariables = pACS->m_pLVE;
                    pACS->m_pLVE->m_pNextVariables = pAlienCall->m_pVariables;
                    ScriptEngine::Free(pAlienCall);
                } else {
                    pAlienCall->m_pVariables->m_pPrevVariables = pSS->m_pVariables;
                    pSS->m_pVariables->m_pNextVariables = pAlienCall->m_pVariables;
                    ScriptEngine::Free(pAlienCall);
                }
                pSS->m_pAlienCall = 0;
            }
            pScriptStateInfo->m_pCurrentScriptState = pSS;
        }
        if ((pSS->m_Flags & (SSF_DEFER_ASYNC | SSF_INASYNC)) == (SSF_DEFER_ASYNC | SSF_INASYNC)) {
            pSS->m_Flags &= ~SSF_DEFER_ASYNC;
        }
        if ((pSS->m_Flags & (SSF_INASYNC | SSF_BLOCKS_ASYNC)) == (SSF_INASYNC | SSF_BLOCKS_ASYNC)) {
            pSS->m_Flags &= ~SSF_INASYNC;
            goto Timeout;
        }
        if ((pSS->m_Flags & SSF_INASYNC) && !pSS->m_pAsyncCall) {
            pSS->m_Flags &= ~SSF_INASYNC;
            TIMETYPE t = fStoredNextRun;
            if (t > 0) {
                t -= g_pSysInterface->FrameTime;
                if (t.secs < 0) {
                    t = 0;
                }
            }
            if (t.secs == 0) {
                goto Timeout;
            }
            m_pScheduleEvent->m_tNextRun = t;
            goto CheckFlags;
        } else {
            switch (static_cast<int>(fRes)) {
            case SCR_TERMINATE:
                m_pScheduleEvent->m_tNextRun = SCR_TERMINATE;
                TerminateScript();
                return;
            case SCR_YIELD:
                m_pScheduleEvent->m_tNextRun = 0.0f;
                return;
            case SCR_SET_PRIORITY: {
                uint32 lPriority = ScriptEngine::SpecialScriptReturn().m_lPriority;
                lPriority = lPriority < 16 ? lPriority : 15;
                m_pScheduleEvent->SetPriority(lPriority);
                continue;
            }
            case SCR_KEEP_RUNNING:
                continue;
            case SCR_FORK:
                ScriptEngine::SpecialScriptReturn().m_pForkReturnScriptState =
                    ForkState(ScriptEngine::SpecialScriptReturn().m_pForkStateController);
                continue;
            case SCR_CONTINUE:
                goto Timeout;
            default:
                goto Assign;
            }
        }
    Timeout:
        fRes = 0.0f;
        if (g_pSysInterface->TimeStampCounter(0, 0) - g_lCurrentScriptMaxTime < 5000) {
            continue;
        }
    Assign:
        m_pScheduleEvent->m_tNextRun = fRes;
    CheckFlags:
        if (!(pSS->m_Flags & SSF_KEEP_RUNNING_MASK)) {
            return;
        }
    }
    m_pScheduleEvent->m_tNextRun = SCR_TERMINATE;
}

// 0x001fc8fc: ZScriptC::FreeThread (352 bytes)
// The thread's root state is released together with everything it owns: the
// alien state chain, async calls, message cues and the local-variable chain
// (unlinked from its neighbours before each entry is freed). The scheduled
// event still holds the freed state info until the whole thread is gone.
bool ZScriptC::FreeThread(ScriptStateInfo *pScriptStateInfo) {
    bool bFreed = false;
    if (pScriptStateInfo) {
        ScriptState *pSS = pScriptStateInfo->m_pRootScriptState;
        ScriptEngine::Free(pSS->m_pStateVariables);
        if (!m_pScheduleEvent->m_pThread) {
            ScriptEngine::Free(pSS->m_pScriptVariables);
            bFreed = true;
            pSS->m_pScriptVariables = 0;
        }
        while (pSS) {
            ScriptState *pAlienCall = pSS->m_pAlienCall;
            LocalVarEntry *pVariables = pSS->m_pVariables;
            while (pSS->m_pAsyncCall) {
                AsyncCall_Struct *pAsyncCall = pSS->m_pAsyncCall;
                pSS->m_pAsyncCall = pAsyncCall->m_pNext;
                ScriptEngine::Free(pAsyncCall->m_pLVE);
                ScriptEngine::Free(pAsyncCall);
            }
            MessageCue *pMessageCue = pSS->m_pMessageCue;
            while (pMessageCue) {
                MessageCue *pNextCue = pMessageCue->m_pNext;
                ScriptEngine::Free(pMessageCue);
                pMessageCue = pNextCue;
            }
            pSS->m_pMessageCue = 0;
            pSS->m_Flags &= ~SSF_MESSAGECOUNT;
            if (pVariables) {
                while (pVariables->m_pPrevVariables) {
                    pVariables = pVariables->m_pPrevVariables;
                }
                while (pVariables) {
                    LocalVarEntry *pNextVariables = pVariables->m_pNextVariables;
                    if (pNextVariables) {
                        pNextVariables->m_pPrevVariables = pVariables->m_pPrevVariables;
                    }
                    pVariables->m_pNextVariables = 0;
                    ScriptEngine::Free(pVariables);
                    pVariables = pNextVariables;
                }
            }
            pSS->m_pVariables = 0;
            ScriptEngine::Free(pSS);
            pSS = pAlienCall;
        }
        ScriptEngine::Free(pScriptStateInfo);
        m_pScheduleEvent->m_pStoredStack = 0;
    }
    return bFreed;
}

// 0x001fca5c: ZScriptC::TerminateScript (124 bytes)
bool ZScriptC::TerminateScript() {
    bool bTerminated = true;
    ZScheduledEvent *pThread = m_pScheduleEvent;
    if (pThread) {
        bTerminated = FreeThread(static_cast<ScriptStateInfo *>(pThread->m_pStoredStack));
        if (bTerminated) {
            DeactivateFrameUpdate();
            DeactivateScheduleUpdate();
            m_lRoutCases &= ~ROUTCASE_Command;
            Remove();
        }
    }
    return bTerminated;
}

// 0x001fcad8: ZScriptC::ForkState (456 bytes)
// A forked state inherits the root state's script and state variables and gets
// its own local-variable chain: the run controller's entry, then a marker entry
// whose controller frees the fork, then the enter controller's entry. An exit
// function index of 0x7fff marks an entry that never reaches an exit; the run
// entry uses -1 instead, which is what the fork-free step tests for.
static const FUNCTIONCONTROLLER ForkStateFree_FUNCTIONCONTROLLER = {
    static_cast<float (*)(ScriptState *)>(ForkStateFree), 0, 0, 0
};
void *g_pForkStateFree = const_cast<FUNCTIONCONTROLLER *>(&ForkStateFree_FUNCTIONCONTROLLER);

ScriptState *ZScriptC::ForkState(const STATECONTROLLER *pStateController) {
    if (!pStateController) {
        return 0;
    }
    ScriptState *pRootScriptState =
        static_cast<ScriptStateInfo *>(m_pScheduleEvent->m_pStoredStack)->m_pRootScriptState;
    ScriptState *pScriptState = 0;
    const SCRIPTCREATOR *pCreator = pRootScriptState->m_pCreator;
    ScriptStateInfo *pNewScriptStateInfo =
        static_cast<ScriptStateInfo *>(ScriptEngine::Alloc(sizeof(ScriptStateInfo)));
    void *stateVariables;
    if (!pNewScriptStateInfo || !(pScriptState = static_cast<ScriptState *>(ScriptEngine::Alloc(sizeof(ScriptState)))) || !(stateVariables = ScriptEngine::Alloc(pCreator->m_lStateVariablesSize))) {
        if (pScriptState) {
            ScriptEngine::Free(pScriptState);
        }
        if (pNewScriptStateInfo) {
            ScriptEngine::Free(pNewScriptStateInfo);
        }
        return 0;
    }
    pScriptState->m_pStateController = pStateController;
    pScriptState->m_pScriptVariables = pRootScriptState->m_pScriptVariables;
    pScriptState->m_pStateVariables = stateVariables;
    pScriptState->m_rThis = pRootScriptState->m_rThis;
    pScriptState->m_pCreator = pCreator;
    if (pStateController->m_lScriptLevel >= pCreator->m_pStateController->m_lScriptLevel) {
        pScriptState->m_pFunctionsVirtualTable = pStateController->m_pFunctionsVirtualTable;
    } else {
        pScriptState->m_pFunctionsVirtualTable = pCreator->m_pStateController->m_pFunctionsVirtualTable;
    }
    uint32 lSize = pStateController->m_pRun->m_lInputSize;
    lSize = lSize < sizeof(LocalVarEntry) ? sizeof(LocalVarEntry) : lSize;
    LocalVarEntry *pVariables = static_cast<LocalVarEntry *>(ScriptEngine::Alloc(lSize));
    pVariables->m_lExitFunctionIndex = -1;
    pScriptState->m_pVariables = pVariables;
    pVariables->m_lFunctionIndex = 0;
    pVariables->m_pFunctionController = pScriptState->m_pStateController->m_pRun;
    if (pStateController->m_pEnter) {
        LocalVarEntry *pForkFreeVars = static_cast<LocalVarEntry *>(ScriptEngine::Alloc(sizeof(LocalVarEntry)));
        pForkFreeVars->m_pFunctionController = &ForkStateFree_FUNCTIONCONTROLLER;
        pForkFreeVars->m_lFunctionIndex = 0;
        pForkFreeVars->m_lExitFunctionIndex = LVE_EXIT_INDEX;
        LocalVarEntry *pEnterVars =
            static_cast<LocalVarEntry *>(ScriptEngine::Alloc(pStateController->m_pEnter->m_lInputSize));
        pScriptState->m_pVariables->m_pNextVariables = pForkFreeVars;
        pEnterVars->m_pPrevVariables = pForkFreeVars;
        pForkFreeVars->m_pNextVariables = pEnterVars;
        pEnterVars->m_lExitFunctionIndex = LVE_EXIT_INDEX;
        pEnterVars->m_pNextVariables = 0;
        pEnterVars->m_pFunctionController = pStateController->m_pEnter;
        pEnterVars->m_lFunctionIndex = 0;
        pForkFreeVars->m_pPrevVariables = pScriptState->m_pVariables;
        pScriptState->m_pVariables = pEnterVars;
    }
    pNewScriptStateInfo->m_pCurrentScriptState = pScriptState;
    pNewScriptStateInfo->m_pRootScriptState = pScriptState;
    ZScheduledScript *pSchedEvent = static_cast<ZScheduledScript *>(m_pScheduleEvent->Fork());
    pSchedEvent->m_pStoredStack = pNewScriptStateInfo;
    pScriptState->m_pThreadInfo = pSchedEvent;
    return pScriptState;
}

// 0x001fcca0: ScriptEngine::Sleep (48 bytes)
void ScriptEngine::Sleep(float fTime) {
    if (g_pZSC) {
        g_pZSC->Sleep(fTime);
    }
}

enum {
    MESSAGE_MEMORY_SIZE = 0x1000,
    MESSAGE_MAX_ALLOCS = 32,
    MESSAGE_MEMORY_START = sizeof(ZOffsetAlloc) + MESSAGE_MAX_ALLOCS * sizeof(ZOffsetAlloc::ZLink)
};

// 0x001fccd0: ZScriptC::Command (832 bytes)
OBM_FN int32 ZScriptC::Command(ZMSG Msg, void *pData) {
    static int lMessageAllocatorCount = 0;
    ZScheduledScript *pFirst = static_cast<ZScheduledScript *>(m_pScheduleEvent);
    ZScheduledScript *pZSC = pFirst;
    while (pZSC) {
        if (pZSC->m_pStoredStack) {
            ScriptState *pSS = static_cast<ScriptStateInfo *>(pZSC->m_pStoredStack)->m_pRootScriptState;
            bool bWasInMessage;
            const SCRIPTCREATOR *pMH;
            const SCRIPTCREATOR *pOrgMH;
            bool bGotAsync;
            const STATECONTROLLER *pStateController;
            AsyncCall_Struct *pACS;
            g_pZSC = pZSC;
            if (!(pSS->m_Flags & SSF_NOMESSAGES)) {
                if (pSS->m_Flags & SSF_MESSAGECUE) {
                    int lNumMessages = (pSS->m_Flags & SSF_MESSAGECOUNT) >> SSF_MESSAGECOUNT_SHIFT;
                    if (lNumMessages != SSF_MAXMESSAGES) {
#if defined(OPENBLOOD_TARGET_PS2)
                        int lMsgBodySize = GetMessageBodySize(Msg);
#else
                        int lMsgBodySize = GetNativeMessageBodySize(Msg);
#endif
                        if (lMsgBodySize >= 0) {
                            MessageCue *pEntry = pSS->m_pMessageCue;
                            MessageCue *pNewEntry;
                            while (pEntry) {
                                if (pEntry->msg == Msg && !memcmp(pEntry + 1, pData, lMsgBodySize)) {
                                    goto AlreadyQueued;
                                }
                                pEntry = pEntry->m_pNext;
                            }
                            pNewEntry = static_cast<MessageCue *>(ScriptEngine::AllocNM(lMsgBodySize + sizeof(MessageCue)));
                            if (pNewEntry) {
                                pNewEntry->msg = Msg;
                                if (lMsgBodySize && pData) {
                                    memcpy(pNewEntry + 1, pData, lMsgBodySize);
                                }
                                if (pSS->m_pMessageCue) {
                                    pSS->m_pMessageCue->m_pLast->m_pNext = pNewEntry;
                                    pSS->m_pMessageCue->m_pLast = pNewEntry;
                                } else {
                                    pSS->m_pMessageCue = pNewEntry;
                                    pNewEntry->m_pLast = pNewEntry;
                                    pSS->m_pMessageCue->m_pNext = 0;
                                }
                                lNumMessages++;
                                pSS->m_Flags = (pSS->m_Flags & ~SSF_MESSAGECOUNT) | (lNumMessages << SSF_MESSAGECOUNT_SHIFT);
                            }
                        AlreadyQueued:;
                        }
                    }
                } else {
                    pMH = pSS->m_pCreator;
                    pOrgMH = pSS->m_pMessageHandler;
                    bWasInMessage = (pSS->m_Flags & SSF_INMESSAGE) != 0;
                    pSS->m_Flags |= SSF_INMESSAGE;
                    pSS->m_pMessageHandler = pMH;
                    if (!g_pMessageAllocator) {
                        char *pMemory = static_cast<char *>(__builtin_alloca(MESSAGE_MEMORY_SIZE));
                        g_pMessageAllocator = reinterpret_cast<ZOffsetAlloc *>(pMemory);
                        ZOffsetAlloc::ZLink *pBuffer = reinterpret_cast<ZOffsetAlloc::ZLink *>(pMemory + sizeof(ZOffsetAlloc));
                        znew_placement<ZOffsetAlloc, int, int, int, ZOffsetAlloc::ZLink *>(pMemory, MESSAGE_MEMORY_START, MESSAGE_MEMORY_SIZE, MESSAGE_MAX_ALLOCS, pBuffer);
                    }
                    bGotAsync = pSS->m_pAsyncCall != 0;
                    lMessageAllocatorCount++;
                    pStateController = pSS->m_pStateController;
                    if (pStateController && pSS->m_pVariables) {
                        bool bMessage = (pSS->m_pVariables->m_lFunctionIndex & LVE_INMESSAGE) != 0;
                        pSS->m_pVariables->m_lFunctionIndex |= LVE_INMESSAGE;
                        if (pStateController->ProcessMessage) {
#if defined(OPENBLOOD_TARGET_PS2)
                            pStateController->ProcessMessage(pSS, Msg, pData);
#else
                            ScriptDeliverMessage(pStateController->ProcessMessage, pSS, Msg, pData);
#endif
                        } else {
                            while (pMH) {
                                pSS->m_pMessageHandler = pMH->m_pParentCreator;
                                if (pMH->ProcessMessage) {
#if defined(OPENBLOOD_TARGET_PS2)
                                    pMH->ProcessMessage(pSS, Msg, pData);
#else
                                    ScriptDeliverMessage(pMH->ProcessMessage, pSS, Msg, pData);
#endif
                                    break;
                                }
                                pMH = pSS->m_pMessageHandler;
                            }
                        }
                        if (!bMessage) {
                            pSS->m_pVariables->m_lFunctionIndex &= ~LVE_INMESSAGE;
                        }
                    }
                    pSS->m_pMessageHandler = pOrgMH;
                    if (!bWasInMessage) {
                        pSS->m_Flags &= ~SSF_INMESSAGE;
                    }
                    pACS = pSS->m_pAsyncCall;
                    if (!bGotAsync && pACS) {
                        pACS->m_fStoredNextRun = pZSC->m_tNextRun;
                        pZSC->Sleep(0.0f);
                    }
                    lMessageAllocatorCount--;
                }
            }
        }
        if (Msg == m_msgEnterCamera && static_cast<int>(pZSC->m_lPriority) >= 7) {
            pZSC->SetPriority(6);
        }
        pZSC = pZSC->GetNextThread();
        if (pZSC == pFirst) {
            break;
        }
    }
    if (g_pMessageAllocator && !lMessageAllocatorCount) {
        g_pMessageAllocator = 0;
    }
    g_pZSC = 0;
    return 0;
}

// 0x001fd010: ZScriptC::End (8 bytes)
void ZScriptC::End() {}

// A save game sweeps every script object once; the first object of the sweep
// resets the running object count that PostInit and the file header consume.
static bool s_bSaving = false;
static int s_lObjectSaveCount = 0;
static ZScriptC *s_pCurrentSaveGameObject = 0;

static void PrepareSave(ScriptState *pSS);

// 0x001fd018: ZScriptC::PreSaveGame (144 bytes)
void ZScriptC::PreSaveGame() {
    if (!s_bSaving) {
        s_bSaving = true;
        s_lObjectSaveCount = 0;
    }
    s_pCurrentSaveGameObject = this;
    ZScheduledEvent *pFirst = m_pScheduleEvent;
    ZScheduledEvent *pThread = pFirst;
    while (pThread) {
        PrepareSave(static_cast<ScriptStateInfo *>(pThread->m_pStoredStack)->m_pRootScriptState);
        pThread = pThread->GetNextThread();
        if (pFirst == pThread) {
            break;
        }
    }
    s_lObjectSaveCount++;
}

// 0x001fd0a8: ZScriptC::PreSave (8 bytes)
void ZScriptC::PreSave(ISerializerStream &stream) {}

static SaveRefEntry *s_pLoadEntries = 0;

static void FixupData(uint16 *pFixup, char *pBlock, bool bUndo, bool bLoading);

// 0x001fd0b0: ZScriptC::LoadSaveGame (1532 bytes)
void ZScriptC::LoadSaveGame(ISerializerStream &stream) {
    uint32 lThreads;
    if (s_bLoading) {
        s_bLoading = false;
        uint32 lCount;
        stream.Exchange(ZToken::Void, lCount);
        s_pLoadEntries = new SaveRefEntry[lCount];
        uint32 i;
        for (i = 0; i < lCount; i++) {
            uint32 lSize;
            uint32 eSrt;
            REF lRef1;
            stream.Exchange(ZToken::Void, lSize);
            stream.Exchange(ZToken::Void, eSrt);
            stream.Exchange(ZToken::Void, lRef1);
            if (eSrt == SRT_EVENTREF) {
                s_pLoadEntries[i].m_pAddr = reinterpret_cast<void *>(lSize);
                s_pLoadEntries[i].m_lSize = 0;
                s_pLoadEntries[i].m_pExtra = reinterpret_cast<const void *>(lRef1);
            } else {
                s_pLoadEntries[i].m_pAddr = ScriptEngine::Alloc(lSize);
                s_pLoadEntries[i].m_lSize = lSize;
                s_pLoadEntries[i].m_pExtra = ScriptEngine::GetAddressInScriptCode(lRef1);
            }
            s_pLoadEntries[i].m_srt = static_cast<SaveRefType>(eSrt);
        }
        for (i = 0; i < lCount; i++) {
            SaveRefEntry &sre = s_pLoadEntries[i];
            if (sre.m_srt != SRT_EVENTREF) {
                stream.ExchangeRaw(ZToken::Void, sre.m_pAddr, sre.m_lSize);
            }
            switch (sre.m_srt) {
            case SRT_NULL:
            case SRT_DYNSTRING:
            case SRT_EVENTREF:
                break;
            case SRT_VARIABLES: {
                LocalVarEntry *pLVE = static_cast<LocalVarEntry *>(sre.m_pAddr);
                if (!pLVE) {
                    break;
                }
                pLVE->m_pFunctionController = static_cast<const FUNCTIONCONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pLVE->m_pFunctionController)));
                pLVE->m_pNextVariables =
                    static_cast<LocalVarEntry *>(s_pLoadEntries[reinterpret_cast<uintptr>(pLVE->m_pNextVariables)].m_pAddr);
                pLVE->m_pPrevVariables =
                    static_cast<LocalVarEntry *>(s_pLoadEntries[reinterpret_cast<uintptr>(pLVE->m_pPrevVariables)].m_pAddr);
                FixupData(static_cast<uint16 *>(const_cast<void *>(sre.m_pExtra)), reinterpret_cast<char *>(pLVE), false, true);
                break;
            }
            case SRT_SCRIPTSTATE: {
                ScriptState *pSS = static_cast<ScriptState *>(sre.m_pAddr);
                if (!pSS) {
                    break;
                }
                pSS->m_pAlienCall = static_cast<ScriptState *>(s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pAlienCall)].m_pAddr);
                pSS->m_pVariables = static_cast<LocalVarEntry *>(s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pVariables)].m_pAddr);
                pSS->m_pStateVariables = s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pStateVariables)].m_pAddr;
                pSS->m_pScriptVariables = s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pScriptVariables)].m_pAddr;
                pSS->m_pFunctionsVirtualTable =
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pFunctionsVirtualTable));
                pSS->m_pStateController = static_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pStateController)));
                pSS->m_pNextStateController = static_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pNextStateController)));
                pSS->m_pPreviousStateController = static_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pPreviousStateController)));
                pSS->m_pCreator = static_cast<const SCRIPTCREATOR *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pCreator)));
                pSS->m_pAsyncCall = static_cast<AsyncCall_Struct *>(s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pAsyncCall)].m_pAddr);
                if (pSS->m_pAsyncCall) {
                    pSS->m_pAsyncCallLast =
                        static_cast<AsyncCall_Struct *>(s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pAsyncCallLast)].m_pAddr);
                } else {
                    pSS->m_pAsyncCallLast = 0;
                }
                pSS->m_pMessageCue = static_cast<MessageCue *>(s_pLoadEntries[reinterpret_cast<uintptr>(pSS->m_pMessageCue)].m_pAddr);
                break;
            }
            case SRT_SCRIPTVARIABLES: {
                const STATECONTROLLER *pStateController = static_cast<const STATECONTROLLER *>(sre.m_pExtra);
                while (pStateController) {
                    FixupData(pStateController->m_lStringOffsets, static_cast<char *>(sre.m_pAddr), false, true);
                    pStateController = pStateController->m_pParent;
                }
                break;
            }
            case SRT_STATEVARIABLES: {
                const STATECONTROLLER *pStateController = static_cast<const STATECONTROLLER *>(sre.m_pExtra);
                while (pStateController) {
                    if (pStateController->m_lLevel < 2) {
                        break;
                    }
                    FixupData(pStateController->m_lStringOffsets, static_cast<char *>(sre.m_pAddr), false, true);
                    pStateController = pStateController->m_pParent;
                }
                break;
            }
            case SRT_ASYNCCALL_STRUCT: {
                AsyncCall_Struct *pAsync = static_cast<AsyncCall_Struct *>(sre.m_pAddr);
                if (!pAsync) {
                    break;
                }
                pAsync->m_pNext = static_cast<AsyncCall_Struct *>(s_pLoadEntries[reinterpret_cast<uintptr>(pAsync->m_pNext)].m_pAddr);
                pAsync->m_pLVE = static_cast<LocalVarEntry *>(s_pLoadEntries[reinterpret_cast<uintptr>(pAsync->m_pLVE)].m_pAddr);
                break;
            }
            case SRT_ENTERS: {
                const STATECONTROLLER **pEnters = static_cast<const STATECONTROLLER **>(sre.m_pAddr);
                if (!pEnters) {
                    break;
                }
                for (int i = 0; i < sre.m_lSize / sizeof(const STATECONTROLLER *); i++) {
                    pEnters[i] = static_cast<const STATECONTROLLER *>(
                        ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pEnters[i])));
                }
                break;
            }
            case SRT_MESSAGECUE: {
                MessageCue *pMessageCue = static_cast<MessageCue *>(sre.m_pAddr);
                if (!pMessageCue) {
                    break;
                }
                pMessageCue->m_pLast = static_cast<MessageCue *>(s_pLoadEntries[reinterpret_cast<uintptr>(pMessageCue->m_pLast)].m_pAddr);
                pMessageCue->m_pNext = static_cast<MessageCue *>(s_pLoadEntries[reinterpret_cast<uintptr>(pMessageCue->m_pNext)].m_pAddr);
                break;
            }
            default:
                ZDebugBreak();
                break;
            }
        }
        for (i = 1; ScriptsPtr[i]; i++) {
            const SCRIPTCREATOR *pCreator = ScriptsPtr[i];
            const SAVEGAMESTATICS *pStatics = pCreator->m_pSaveGameStatics;
            for (;; pStatics++) {
                if (pStatics->m_eType < SGST_END) {
                    if (pStatics->m_eType == SGST_RAW) {
                        stream.ExchangeRaw(ZToken::Void, pStatics->m_pAddr, pStatics->m_lSize);
                    } else {
                        ZDebugBreak();
                    }
                } else if (pStatics->m_eType == SGST_END) {
                    break;
                }
            }
        }
    }
    stream.Exchange(ZToken::Void, lThreads);
    ZScheduledScript *pSchedEvent = static_cast<ZScheduledScript *>(m_pScheduleEvent);
    for (uint32 i = 0; i < lThreads; i++) {
        REF r1;
        REF r2;
        uint32 lPriority;
        float fTimeLeft;
        stream.Exchange(ZToken::Void, r1);
        stream.Exchange(ZToken::Void, r2);
        stream.Exchange(ZToken::Void, lPriority);
        stream.Exchange(ZToken::Void, fTimeLeft);
        ScriptStateInfo *pInitialScriptStateInfo = static_cast<ScriptStateInfo *>(ScriptEngine::Alloc(sizeof(ScriptStateInfo)));
        if (!pInitialScriptStateInfo) {
            ZDebugBreak();
        }
        pInitialScriptStateInfo->m_pRootScriptState = static_cast<ScriptState *>(s_pLoadEntries[r1].m_pAddr);
        pInitialScriptStateInfo->m_pCurrentScriptState = static_cast<ScriptState *>(s_pLoadEntries[r2].m_pAddr);
        if (i) {
            pSchedEvent = pSchedEvent->Fork();
        }
        pSchedEvent->m_pStoredStack = pInitialScriptStateInfo;
        pSchedEvent->SetPriority(lPriority);
        pSchedEvent->Sleep(fTimeLeft);
        pInitialScriptStateInfo->m_pRootScriptState->m_pThreadInfo = pSchedEvent;
    }
}

static void FixupSaveTable(bool bUndo);

// 0x001fd6ac: ZScriptC::PostSave (1344 bytes)
void ZScriptC::PostSave(ISerializerStream &stream) {
    static int s_lCount = 0;
    if (s_bSaving) {
        s_lCount = 0;
        s_bSaving = false;
        FixupSaveTable(false);
        uint32 i;
        uint32 lCount = g_pSaveTable->size();
        stream.Exchange(ZToken::Void, lCount);
        for (i = 0; i < lCount; i++) {
            const SaveRefEntry &sre = (*g_pSaveTable)[i];
            uint32 eSrt = sre.m_srt;
            uint32 lSize;
            REF lRef1;
            if (eSrt == SRT_EVENTREF) {
                lSize = reinterpret_cast<uintptr>(sre.m_pAddr);
                lRef1 = reinterpret_cast<REF>(sre.m_pExtra);
            } else {
                lSize = sre.m_lSize;
                lRef1 = ScriptEngine::GetOffsetInScriptCode(sre.m_pExtra);
            }
            stream.Exchange(ZToken::Void, lSize);
            stream.Exchange(ZToken::Void, eSrt);
            stream.Exchange(ZToken::Void, lRef1);
        }
        for (i = 0; i < lCount; i++) {
            const SaveRefEntry &sre = (*g_pSaveTable)[i];
            if (sre.m_srt != SRT_EVENTREF) {
                stream.ExchangeRaw(ZToken::Void, sre.m_pAddr, sre.m_lSize);
            }
        }
        FixupSaveTable(true);
        for (i = 1; ScriptsPtr[i]; i++) {
            const SCRIPTCREATOR *pCreator = ScriptsPtr[i];
            const SAVEGAMESTATICS *pStatics = pCreator->m_pSaveGameStatics;
            for (;; pStatics++) {
                switch (pStatics->m_eType) {
                case SGST_RAW:
                    stream.ExchangeRaw(ZToken::Void, pStatics->m_pAddr, pStatics->m_lSize);
                    continue;
                case SGST_STRING:
                case SGST_THREAD:
                case SGST_STATEREF:
                case SGST_EVENTREF:
                    ZDebugBreak();
                    continue;
                case SGST_END:
                    break;
                default:
                    continue;
                }
                break;
            }
        }
    }
    uint32 lThreads = GetNrThreads();
    stream.Exchange(ZToken::Void, lThreads);
    ZScheduledScript *pZSC = static_cast<ZScheduledScript *>(m_pScheduleEvent);
    for (uint32 i = 0; i < lThreads; i++) {
        ScriptStateInfo *pScriptStateInfo = static_cast<ScriptStateInfo *>(pZSC->m_pStoredStack);
        REF r1;
        REF r2;
        uint32 lPriority;
        float fTimeLeft;
        r1 = (*g_pSavedPointersMap)[pScriptStateInfo->m_pRootScriptState];
        r2 = (*g_pSavedPointersMap)[pScriptStateInfo->m_pCurrentScriptState];
        stream.Exchange(ZToken::Void, r1);
        stream.Exchange(ZToken::Void, r2);
        fTimeLeft = pZSC->GetSleepTimeLeft();
        lPriority = pZSC->m_lPriority;
        stream.Exchange(ZToken::Void, lPriority);
        stream.Exchange(ZToken::Void, fTimeLeft);
        pZSC = pZSC->GetNextThread();
    }
    if (++s_lCount == s_lObjectSaveCount) {
        g_pSaveTable->clear();
        ISaveMemoryManager::Free(g_pSaveTable);
        g_pSaveTable = 0;
        g_pSavedPointersMap->clear();
        ISaveMemoryManager::Free(g_pSavedPointersMap);
        g_pSavedPointersMap = 0;
    }
}

// The virtual PostInit hook releases the save-table load list built by PostLoad.
// The shipped code frees that array through scalar operator delete.
// 0x001fdbec: ZScriptC::PostInit (44 bytes)
void ZScriptC::PostInit() {
    delete s_pLoadEntries;
    s_pLoadEntries = 0;
}

// The save table is built on the first save. Entry 0 is a reserved null block,
// so the first committed block always gets index 1.
static void PrepareScriptState(ScriptState *pSS);

// 0x001fdc18: PrepareSave (428 bytes)
static void PrepareSave(ScriptState *pSS) {
    if (!g_pSavedPointersMap) {
        void *pSaveTableMapMem = ISaveMemoryManager::Alloc(sizeof(SaveTableMap));
        void *pSaveTableVectorMem = ISaveMemoryManager::Alloc(sizeof(SaveTableVector));
        g_pSavedPointersMap = znew_placement<SaveTableMap>(pSaveTableMapMem);
        (*g_pSavedPointersMap)[0] = 0;
        g_pSaveTable = znew_placement<SaveTableVector>(pSaveTableVectorMem);
        g_pSaveTable->push_back(SaveRefEntry());
    }
    PrepareScriptState(pSS);
}

#if defined(OPENBLOOD_TARGET_PS2)
// 0x001fddc4: FixupData (1396 bytes)
static void FixupData(uint16 *pFixup, char *pBlock, bool bUndo, bool bLoading) {
    if (!pBlock) {
        return;
    }
    if (!pFixup) {
        return;
    }
    ScriptEngine::AllocSize(pBlock);
    for (;;) {
        int lCode = *pFixup++;
        if (lCode == FIXUP_END) {
            break;
        }
        int lStart = *pFixup++;
        int lEnd = *pFixup++;
        uint32 *pSt = reinterpret_cast<uint32 *>(pBlock + lStart);
        uint32 *pEn = reinterpret_cast<uint32 *>(pBlock + lEnd);
        switch (lCode) {
        case FIXUP_STRINGS:
            for (; pSt < pEn; pSt++) {
                if (bLoading || bUndo) {
                    if (static_cast<int>(*pSt) < 0) {
                        *pSt = reinterpret_cast<uintptr>(ScriptEngine::GetAddressInScriptCode(*pSt));
                    } else if (bLoading) {
                        *pSt = reinterpret_cast<uintptr>(s_pLoadEntries[*pSt].m_pAddr);
                    } else if (bUndo) {
                        *pSt = reinterpret_cast<uintptr>((*g_pSaveTable)[*pSt].m_pAddr);
                    }
                } else if (ScriptEngine::IsScriptCode(reinterpret_cast<void *>(*pSt))) {
                    *pSt = ScriptEngine::GetOffsetInScriptCode(reinterpret_cast<void *>(*pSt));
                } else {
                    *pSt = (*g_pSavedPointersMap)[reinterpret_cast<void *>(*pSt)];
                }
            }
            break;
        case FIXUP_SCRIPTSTATES:
            for (; pSt < pEn; pSt++) {
                if (bLoading) {
                    *pSt = reinterpret_cast<uintptr>(s_pLoadEntries[*pSt].m_pAddr);
                } else if (bUndo) {
                    *pSt = reinterpret_cast<uintptr>((*g_pSaveTable)[*pSt].m_pAddr);
                } else {
                    *pSt = (*g_pSavedPointersMap)[reinterpret_cast<void *>(*pSt)];
                }
            }
            break;
        case FIXUP_CODEPOINTERS:
        case FIXUP_CODEPOINTERS_ALT:
            for (; pSt < pEn; pSt++) {
                if (bLoading || bUndo) {
                    *pSt = reinterpret_cast<uintptr>(ScriptEngine::GetAddressInScriptCode(*pSt));
                } else {
                    *pSt = ScriptEngine::GetOffsetInScriptCode(reinterpret_cast<void *>(*pSt));
                }
            }
            break;
        case FIXUP_ENTERS:
            if (bLoading || bUndo) {
                if (pSt[FIXUP_ENTERS_BLOCK]) {
                    if (bLoading) {
                        pSt[FIXUP_ENTERS_BLOCK] = reinterpret_cast<uintptr>(s_pLoadEntries[pSt[FIXUP_ENTERS_BLOCK]].m_pAddr);
                    } else if (bUndo) {
                        pSt[FIXUP_ENTERS_BLOCK] = reinterpret_cast<uintptr>((*g_pSaveTable)[pSt[FIXUP_ENTERS_BLOCK]].m_pAddr);
                    }
                }
                pSt[FIXUP_ENTERS_FIRSTCODE] =
                    reinterpret_cast<uintptr>(ScriptEngine::GetAddressInScriptCode(pSt[FIXUP_ENTERS_FIRSTCODE]));
                pSt[FIXUP_ENTERS_SECONDCODE] =
                    reinterpret_cast<uintptr>(ScriptEngine::GetAddressInScriptCode(pSt[FIXUP_ENTERS_SECONDCODE]));
            } else {
                if (pSt[FIXUP_ENTERS_BLOCK]) {
                    pSt[FIXUP_ENTERS_BLOCK] = (*g_pSavedPointersMap)[reinterpret_cast<void *>(pSt[FIXUP_ENTERS_BLOCK])];
                }
                pSt[FIXUP_ENTERS_FIRSTCODE] =
                    ScriptEngine::GetOffsetInScriptCode(reinterpret_cast<void *>(pSt[FIXUP_ENTERS_FIRSTCODE]));
                pSt[FIXUP_ENTERS_SECONDCODE] =
                    ScriptEngine::GetOffsetInScriptCode(reinterpret_cast<void *>(pSt[FIXUP_ENTERS_SECONDCODE]));
            }
            break;
        case FIXUP_EVENTREFS:
            for (; pSt < pEn; pSt += 2) {
                if (!pSt[1]) {
                    continue;
                }
                if (bLoading) {
                    const SaveRefEntry &sre = s_pLoadEntries[pSt[1]];
                    pSt[1] = reinterpret_cast<uintptr>(
                        static_cast<char *>(s_pLoadEntries[reinterpret_cast<uintptr>(sre.m_pExtra)].m_pAddr) + reinterpret_cast<uintptr>(sre.m_pAddr));
                } else if (bUndo) {
                    const SaveRefEntry &sre = (*g_pSaveTable)[pSt[1]];
                    pSt[1] = reinterpret_cast<uintptr>(
                        static_cast<char *>((*g_pSaveTable)[reinterpret_cast<uintptr>(sre.m_pExtra)].m_pAddr) + reinterpret_cast<uintptr>(sre.m_pAddr));
                } else {
                    pSt[1] = (*g_pSavedPointersMap)[reinterpret_cast<void *&>(pSt[1])];
                }
            }
            break;
        }
    }
}
#else
struct ScriptStateEnters {
    LocalVarEntry m_Header;
    const STATECONTROLLER **m_ppEnters;
    uint16 m_lEnterCount;
    uint16 m_lExitCount;
    const STATECONTROLLER *m_pTarget;
    const STATECONTROLLER *m_pPrevious;
};

static void *SavedBlock(uintptr lIndex, bool bLoading) {
    return bLoading ? s_pLoadEntries[lIndex].m_pAddr : (*g_pSaveTable)[lIndex].m_pAddr;
}

static void SaveCodeSlot(uintptr &lSlot) {
    lSlot = ScriptEngine::GetOffsetInScriptCode(reinterpret_cast<void *>(lSlot));
}

static void RestoreCodeSlot(uintptr &lSlot) {
    lSlot = reinterpret_cast<uintptr>(ScriptEngine::GetAddressInScriptCode(lSlot));
}

static void FixupData(uint16 *pFixup, char *pBlock, bool bUndo, bool bLoading) {
    if (!pBlock) {
        return;
    }
    if (!pFixup) {
        return;
    }
    bool bRestore = bLoading || bUndo;
    for (;;) {
        int lCode = *pFixup++;
        if (lCode == FIXUP_END) {
            break;
        }
        int lStart = *pFixup++;
        int lEnd = *pFixup++;
        uintptr *pSt = reinterpret_cast<uintptr *>(pBlock + lStart);
        uintptr *pEn = reinterpret_cast<uintptr *>(pBlock + lEnd);
        switch (lCode) {
        case FIXUP_STRINGS:
            for (; pSt < pEn; pSt++) {
                if (bRestore) {
                    if (static_cast<int32>(*pSt) < 0) {
                        RestoreCodeSlot(*pSt);
                    } else {
                        *pSt = reinterpret_cast<uintptr>(SavedBlock(*pSt, bLoading));
                    }
                } else if (ScriptEngine::IsScriptCode(reinterpret_cast<void *>(*pSt))) {
                    SaveCodeSlot(*pSt);
                } else {
                    *pSt = (*g_pSavedPointersMap)[reinterpret_cast<void *>(*pSt)];
                }
            }
            break;
        case FIXUP_SCRIPTSTATES:
            for (; pSt < pEn; pSt++) {
                if (bRestore) {
                    *pSt = reinterpret_cast<uintptr>(SavedBlock(*pSt, bLoading));
                } else {
                    *pSt = (*g_pSavedPointersMap)[reinterpret_cast<void *>(*pSt)];
                }
            }
            break;
        case FIXUP_CODEPOINTERS:
        case FIXUP_CODEPOINTERS_ALT:
            for (; pSt < pEn; pSt++) {
                if (bRestore) {
                    RestoreCodeSlot(*pSt);
                } else {
                    SaveCodeSlot(*pSt);
                }
            }
            break;
        case FIXUP_ENTERS: {
            ScriptStateEnters *pEnters = reinterpret_cast<ScriptStateEnters *>(pSt);
            uintptr &lBlock = reinterpret_cast<uintptr &>(pEnters->m_ppEnters);
            uintptr &lTarget = reinterpret_cast<uintptr &>(pEnters->m_pTarget);
            uintptr &lPrevious = reinterpret_cast<uintptr &>(pEnters->m_pPrevious);
            if (bRestore) {
                if (lBlock) {
                    lBlock = reinterpret_cast<uintptr>(SavedBlock(lBlock, bLoading));
                }
                RestoreCodeSlot(lTarget);
                RestoreCodeSlot(lPrevious);
            } else {
                if (lBlock) {
                    lBlock = (*g_pSavedPointersMap)[reinterpret_cast<void *>(lBlock)];
                }
                SaveCodeSlot(lTarget);
                SaveCodeSlot(lPrevious);
            }
            break;
        }
        case FIXUP_EVENTREFS:
            for (ZSC_EVENT *pEvent = reinterpret_cast<ZSC_EVENT *>(pSt); pEvent < reinterpret_cast<ZSC_EVENT *>(pEn);
                pEvent++) {
                uintptr &lData = reinterpret_cast<uintptr &>(pEvent->pData);
                if (!lData) {
                    continue;
                }
                if (bRestore) {
                    const SaveRefEntry &sre = bLoading ? s_pLoadEntries[lData] : (*g_pSaveTable)[lData];
                    char *pOwner = static_cast<char *>(SavedBlock(reinterpret_cast<uintptr>(sre.m_pExtra), bLoading));
                    lData = reinterpret_cast<uintptr>(pOwner + reinterpret_cast<uintptr>(sre.m_pAddr));
                } else {
                    lData = (*g_pSavedPointersMap)[pEvent->pData];
                }
            }
            break;
        }
    }
}
#endif

// 0x001fe338: FixupSaveTable (3156 bytes)
static void FixupSaveTable(bool bUndo) {
    for (uint32 i = 0; i < g_pSaveTable->size(); i++) {
        SaveRefEntry &sre = (*g_pSaveTable)[i];
        switch (sre.m_srt) {
        case SRT_NULL:
        case SRT_DYNSTRING:
        case SRT_EVENTREF:
            break;
        case SRT_VARIABLES: {
            LocalVarEntry *pLVE = static_cast<LocalVarEntry *>(sre.m_pAddr);
            if (!bUndo) {
                pLVE->m_pFunctionController = reinterpret_cast<const FUNCTIONCONTROLLER *>(
                    ScriptEngine::GetOffsetInScriptCode(pLVE->m_pFunctionController));
                pLVE->m_pNextVariables = reinterpret_cast<LocalVarEntry *>((*g_pSavedPointersMap)[pLVE->m_pNextVariables]);
                pLVE->m_pPrevVariables = reinterpret_cast<LocalVarEntry *>((*g_pSavedPointersMap)[pLVE->m_pPrevVariables]);
                FixupData(static_cast<uint16 *>(const_cast<void *>(sre.m_pExtra)), reinterpret_cast<char *>(pLVE), false, false);
            } else {
                pLVE->m_pFunctionController = static_cast<const FUNCTIONCONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pLVE->m_pFunctionController)));
                pLVE->m_pNextVariables = static_cast<LocalVarEntry *>(
                    (*g_pSaveTable)[reinterpret_cast<uintptr>(pLVE->m_pNextVariables)].m_pAddr);
                pLVE->m_pPrevVariables = static_cast<LocalVarEntry *>(
                    (*g_pSaveTable)[reinterpret_cast<uintptr>(pLVE->m_pPrevVariables)].m_pAddr);
                FixupData(static_cast<uint16 *>(const_cast<void *>(sre.m_pExtra)), reinterpret_cast<char *>(pLVE), true, false);
            }
            break;
        }
        case SRT_SCRIPTSTATE: {
            ScriptState *pSS = static_cast<ScriptState *>(sre.m_pAddr);
            if (!pSS) {
                break;
            }
            if (!bUndo) {
                pSS->m_pAlienCall = reinterpret_cast<ScriptState *>((*g_pSavedPointersMap)[pSS->m_pAlienCall]);
                pSS->m_pVariables = reinterpret_cast<LocalVarEntry *>((*g_pSavedPointersMap)[pSS->m_pVariables]);
                pSS->m_pStateVariables = reinterpret_cast<void *>((*g_pSavedPointersMap)[pSS->m_pStateVariables]);
                pSS->m_pScriptVariables = reinterpret_cast<void *>((*g_pSavedPointersMap)[pSS->m_pScriptVariables]);
                pSS->m_pFunctionsVirtualTable = reinterpret_cast<const void *>(
                    ScriptEngine::GetOffsetInScriptCode(pSS->m_pFunctionsVirtualTable));
                pSS->m_pStateController = reinterpret_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetOffsetInScriptCode(pSS->m_pStateController));
                pSS->m_pNextStateController = reinterpret_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetOffsetInScriptCode(pSS->m_pNextStateController));
                pSS->m_pPreviousStateController = reinterpret_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetOffsetInScriptCode(pSS->m_pPreviousStateController));
                pSS->m_pCreator = reinterpret_cast<const SCRIPTCREATOR *>(ScriptEngine::GetOffsetInScriptCode(pSS->m_pCreator));
                pSS->m_pAsyncCall = reinterpret_cast<AsyncCall_Struct *>((*g_pSavedPointersMap)[pSS->m_pAsyncCall]);
                if (pSS->m_pAsyncCall) {
                    pSS->m_pAsyncCallLast = reinterpret_cast<AsyncCall_Struct *>((*g_pSavedPointersMap)[pSS->m_pAsyncCallLast]);
                } else {
                    pSS->m_pAsyncCallLast = 0;
                }
                pSS->m_pMessageCue = reinterpret_cast<MessageCue *>((*g_pSavedPointersMap)[pSS->m_pMessageCue]);
            } else {
                pSS->m_pAlienCall = static_cast<ScriptState *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pAlienCall)].m_pAddr);
                pSS->m_pVariables = static_cast<LocalVarEntry *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pVariables)].m_pAddr);
                pSS->m_pStateVariables = (*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pStateVariables)].m_pAddr;
                pSS->m_pScriptVariables = (*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pScriptVariables)].m_pAddr;
                pSS->m_pFunctionsVirtualTable =
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pFunctionsVirtualTable));
                pSS->m_pStateController = static_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pStateController)));
                pSS->m_pNextStateController = static_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pNextStateController)));
                pSS->m_pPreviousStateController = static_cast<const STATECONTROLLER *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pPreviousStateController)));
                pSS->m_pCreator = static_cast<const SCRIPTCREATOR *>(
                    ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pSS->m_pCreator)));
                pSS->m_pAsyncCall = static_cast<AsyncCall_Struct *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pAsyncCall)].m_pAddr);
                if (pSS->m_pAsyncCall) {
                    pSS->m_pAsyncCallLast = static_cast<AsyncCall_Struct *>(
                        (*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pAsyncCallLast)].m_pAddr);
                } else {
                    pSS->m_pAsyncCallLast = 0;
                }
                pSS->m_pMessageCue = static_cast<MessageCue *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pSS->m_pMessageCue)].m_pAddr);
            }
            break;
        }
        case SRT_SCRIPTVARIABLES: {
            const STATECONTROLLER *pStateController = static_cast<const STATECONTROLLER *>(sre.m_pExtra);
            while (pStateController) {
                FixupData(pStateController->m_lStringOffsets, static_cast<char *>(sre.m_pAddr), bUndo, false);
                pStateController = pStateController->m_pParent;
            }
            break;
        }
        case SRT_STATEVARIABLES: {
            const STATECONTROLLER *pStateController = static_cast<const STATECONTROLLER *>(sre.m_pExtra);
            while (pStateController) {
                if (pStateController->m_lLevel < 2) {
                    break;
                }
                FixupData(pStateController->m_lStringOffsets, static_cast<char *>(sre.m_pAddr), bUndo, false);
                pStateController = pStateController->m_pParent;
            }
            break;
        }
        case SRT_ASYNCCALL_STRUCT: {
            AsyncCall_Struct *pAsync = static_cast<AsyncCall_Struct *>(sre.m_pAddr);
            if (!pAsync) {
                break;
            }
            if (!bUndo) {
                pAsync->m_pNext = reinterpret_cast<AsyncCall_Struct *>((*g_pSavedPointersMap)[pAsync->m_pNext]);
                pAsync->m_pLVE = reinterpret_cast<LocalVarEntry *>((*g_pSavedPointersMap)[pAsync->m_pLVE]);
            } else {
                pAsync->m_pNext = static_cast<AsyncCall_Struct *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pAsync->m_pNext)].m_pAddr);
                pAsync->m_pLVE = static_cast<LocalVarEntry *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pAsync->m_pLVE)].m_pAddr);
            }
            break;
        }
        case SRT_ENTERS: {
            const STATECONTROLLER **pEnters = static_cast<const STATECONTROLLER **>(sre.m_pAddr);
            if (!pEnters) {
                break;
            }
            if (!bUndo) {
                for (int i = 0; i < sre.m_lSize / sizeof(const STATECONTROLLER *); i++) {
                    pEnters[i] = reinterpret_cast<const STATECONTROLLER *>(ScriptEngine::GetOffsetInScriptCode(pEnters[i]));
                }
            } else {
                for (int i = 0; i < sre.m_lSize / sizeof(const STATECONTROLLER *); i++) {
                    pEnters[i] = static_cast<const STATECONTROLLER *>(
                        ScriptEngine::GetAddressInScriptCode(reinterpret_cast<REF>(pEnters[i])));
                }
            }
            break;
        }
        case SRT_MESSAGECUE: {
            MessageCue *pMessageCue = static_cast<MessageCue *>(sre.m_pAddr);
            if (!pMessageCue) {
                break;
            }
            if (!bUndo) {
                pMessageCue->m_pLast = reinterpret_cast<MessageCue *>((*g_pSavedPointersMap)[pMessageCue->m_pLast]);
                pMessageCue->m_pNext = reinterpret_cast<MessageCue *>((*g_pSavedPointersMap)[pMessageCue->m_pNext]);
            } else {
                pMessageCue->m_pLast = static_cast<MessageCue *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pMessageCue->m_pLast)].m_pAddr);
                pMessageCue->m_pNext = static_cast<MessageCue *>((*g_pSaveTable)[reinterpret_cast<uintptr>(pMessageCue->m_pNext)].m_pAddr);
            }
            break;
        }
        default:
            ZDebugBreak();
            break;
        }
    }
}

static void PrepareScriptState(ScriptState *pSS);

#if defined(OPENBLOOD_TARGET_PS2)
// 0x001fef8c: PrepareData (1572 bytes)
static void PrepareData(uint16 *pFixup, char *pBlock) {
    if (!pBlock) {
        return;
    }
    if (!pFixup) {
        return;
    }
    const int32 lLength = ScriptEngine::AllocSize(pBlock);
    for (;;) {
        int lCode = *pFixup++;
        if (lCode == FIXUP_END) {
            break;
        }
        int lStart = *pFixup++;
        int lEnd = *pFixup++;
        uint32 *pSt = reinterpret_cast<uint32 *>(pBlock + lStart);
        uint32 *pEn = reinterpret_cast<uint32 *>(pBlock + lEnd);
        switch (lCode) {
        case FIXUP_STRINGS:
            for (; pSt < pEn; pSt++) {
                const char *pString = reinterpret_cast<const char *>(*pSt);
                if (pString && !ScriptEngine::IsScriptCode(pString)) {
                    SaveRefEntry sre = { const_cast<char *>(pString), strlen(pString) + 1, SRT_DYNSTRING, 0 };
                    REF res = g_pSaveTable->size();
                    g_pSaveTable->push_back(sre);
                    (*g_pSavedPointersMap)[static_cast<void *>(const_cast<char *>(pString))] = res;
                }
            }
            break;
        case FIXUP_ENTERS:
            if (!pSt[FIXUP_ENTERS_BLOCK]) {
                return;
            }
            if (!(*g_pSavedPointersMap)[reinterpret_cast<void *>(pSt[FIXUP_ENTERS_BLOCK])]) {
                SaveRefEntry sre = { reinterpret_cast<void *>(pSt[FIXUP_ENTERS_BLOCK]),
                    ScriptEngine::AllocSize(reinterpret_cast<void *>(pSt[FIXUP_ENTERS_BLOCK])), SRT_ENTERS, 0 };
                REF res = g_pSaveTable->size();
                g_pSaveTable->push_back(sre);
                (*g_pSavedPointersMap)[reinterpret_cast<void *&>(pSt[FIXUP_ENTERS_BLOCK])] = res;
            }
            break;
        case FIXUP_EVENTREFS:
            for (; pSt < pEn; pSt += 2) {
                if (pSt[1]) {
                    int lOffset = reinterpret_cast<char *>(pSt[1]) - pBlock;
                    if (lOffset >= 0 && lOffset < lLength) {
                        SaveRefEntry sre = { reinterpret_cast<void *>(lOffset), 0, SRT_EVENTREF,
                            reinterpret_cast<const void *>((*g_pSavedPointersMap)[pBlock]) };
                        REF res = g_pSaveTable->size();
                        g_pSaveTable->push_back(sre);
                        (*g_pSavedPointersMap)[reinterpret_cast<void *>(pSt[1])] = res;
                    }
                }
            }
            break;
        case FIXUP_SCRIPTSTATES:
            for (; pSt < pEn; pSt++) {
                ScriptState *pSS = reinterpret_cast<ScriptState *>(*pSt);
                if (s_pCurrentSaveGameObject->IsValidThread(pSS)) {
                    PrepareScriptState(reinterpret_cast<ScriptState *>(*pSt));
                } else {
                    *pSt = 0;
                }
            }
            break;
        }
    }
}
#else
static void PrepareData(uint16 *pFixup, char *pBlock) {
    if (!pBlock) {
        return;
    }
    if (!pFixup) {
        return;
    }
    const int32 lLength = ScriptEngine::AllocSize(pBlock);
    for (;;) {
        int lCode = *pFixup++;
        if (lCode == FIXUP_END) {
            break;
        }
        int lStart = *pFixup++;
        int lEnd = *pFixup++;
        uintptr *pSt = reinterpret_cast<uintptr *>(pBlock + lStart);
        uintptr *pEn = reinterpret_cast<uintptr *>(pBlock + lEnd);
        switch (lCode) {
        case FIXUP_STRINGS:
            for (; pSt < pEn; pSt++) {
                const char *pString = reinterpret_cast<const char *>(*pSt);
                if (pString && !ScriptEngine::IsScriptCode(pString)) {
                    SaveRefEntry sre = { const_cast<char *>(pString), static_cast<uint32>(strlen(pString) + 1), SRT_DYNSTRING, 0 };
                    REF res = g_pSaveTable->size();
                    g_pSaveTable->push_back(sre);
                    (*g_pSavedPointersMap)[static_cast<void *>(const_cast<char *>(pString))] = res;
                }
            }
            break;
        case FIXUP_ENTERS: {
            void *pBlockOfEnters = reinterpret_cast<ScriptStateEnters *>(pSt)->m_ppEnters;
            if (!pBlockOfEnters) {
                return;
            }
            if (!(*g_pSavedPointersMap)[pBlockOfEnters]) {
                SaveRefEntry sre = { pBlockOfEnters, ScriptEngine::AllocSize(pBlockOfEnters), SRT_ENTERS, 0 };
                REF res = g_pSaveTable->size();
                g_pSaveTable->push_back(sre);
                (*g_pSavedPointersMap)[pBlockOfEnters] = res;
            }
            break;
        }
        case FIXUP_EVENTREFS:
            for (ZSC_EVENT *pEvent = reinterpret_cast<ZSC_EVENT *>(pSt); pEvent < reinterpret_cast<ZSC_EVENT *>(pEn);
                pEvent++) {
                if (pEvent->pData) {
                    intptr lOffset = static_cast<char *>(pEvent->pData) - pBlock;
                    if (lOffset >= 0 && lOffset < lLength) {
                        SaveRefEntry sre = { reinterpret_cast<void *>(lOffset), 0, SRT_EVENTREF,
                            reinterpret_cast<const void *>(static_cast<uintptr>((*g_pSavedPointersMap)[pBlock])) };
                        REF res = g_pSaveTable->size();
                        g_pSaveTable->push_back(sre);
                        (*g_pSavedPointersMap)[pEvent->pData] = res;
                    }
                }
            }
            break;
        case FIXUP_SCRIPTSTATES:
            for (; pSt < pEn; pSt++) {
                ScriptState *pSS = reinterpret_cast<ScriptState *>(*pSt);
                if (s_pCurrentSaveGameObject->IsValidThread(pSS)) {
                    PrepareScriptState(pSS);
                } else {
                    *pSt = 0;
                }
            }
            break;
        }
    }
}
#endif

// Every entry of a thread's local-variable chain is committed with the size it
// occupies in save memory and the string-offset table of its controller; the
// entries it links to are committed as well.
static void PrepareData(uint16 *pFixup, char *pBlock);

// 0x001ff5b0: PrepareVariables (576 bytes)
static void PrepareVariables(LocalVarEntry *pVars) {
    if (!pVars) {
        return;
    }
    if ((*g_pSavedPointersMap)[pVars]) {
        return;
    }
    const FUNCTIONCONTROLLER *pFC = pVars->m_pFunctionController;
    SaveRefEntry sre;
    sre.m_lSize = ScriptEngine::AllocSize(pVars);
    sre.m_srt = SRT_VARIABLES;
    sre.m_pAddr = pVars;
    sre.m_pExtra = pFC ? pFC->m_lStringOffsets : 0;
    REF res = g_pSaveTable->size();
    g_pSaveTable->push_back(sre);
    (*g_pSavedPointersMap)[pVars] = res;
    PrepareVariables(pVars->m_pNextVariables);
    PrepareVariables(pVars->m_pPrevVariables);
    if (pFC) {
        PrepareData(pFC->m_lStringOffsets, static_cast<char *>(sre.m_pAddr));
    }
}

// 0x001ff7f0: PrepareStateVariables (568 bytes)
// A state variable block is committed with its controller chain's string
// offsets; levels below two belong to the creator and are already covered.
static void PrepareStateVariables(ScriptState *pSS) {
    if (!pSS->m_pStateVariables) {
        return;
    }
    if ((*g_pSavedPointersMap)[pSS->m_pStateVariables]) {
        return;
    }
    const STATECONTROLLER *pStateController = pSS->m_pStateController;
    REF res = g_pSaveTable->size();
    SaveRefEntry sre;
    sre.m_pAddr = pSS->m_pStateVariables;
    sre.m_lSize = pSS->m_pCreator->m_lStateVariablesSize;
    sre.m_srt = SRT_STATEVARIABLES;
    sre.m_pExtra = pStateController;
    g_pSaveTable->push_back(sre);
    (*g_pSavedPointersMap)[pSS->m_pStateVariables] = res;
    while (pStateController) {
        if (pStateController->m_lLevel < 2) {
            break;
        }
        PrepareData(pStateController->m_lStringOffsets, static_cast<char *>(sre.m_pAddr));
        pStateController = pStateController->m_pParent;
    }
}

// 0x001ffa28: PrepareScriptVariables (544 bytes)
// A script variable block is shared by every state of the thread, so it is
// committed once with the string offsets of the whole creator chain.
static void PrepareScriptVariables(ScriptState *pSS) {
    if (!pSS->m_pScriptVariables) {
        return;
    }
    if ((*g_pSavedPointersMap)[pSS->m_pScriptVariables]) {
        return;
    }
    const SCRIPTCREATOR *pCreator = pSS->m_pCreator;
    const STATECONTROLLER *pStateController = pCreator->m_pStateController;
    REF res = g_pSaveTable->size();
    SaveRefEntry sre;
    sre.m_pAddr = pSS->m_pScriptVariables;
    sre.m_lSize = pCreator->m_lScriptVariablesSize;
    sre.m_srt = SRT_SCRIPTVARIABLES;
    sre.m_pExtra = pStateController;
    g_pSaveTable->push_back(sre);
    (*g_pSavedPointersMap)[pSS->m_pScriptVariables] = res;
    while (pStateController) {
        PrepareData(pStateController->m_lStringOffsets, static_cast<char *>(sre.m_pAddr));
        pStateController = pStateController->m_pParent;
    }
}

// 0x001ffc48: PrepareAsyncCall (544 bytes)
// An async call commits its own block, then the calls queued behind it and the
// local variables its controller owns.
static void PrepareAsyncCall(AsyncCall_Struct *pAsync) {
    if (!pAsync) {
        return;
    }
    if ((*g_pSavedPointersMap)[pAsync]) {
        return;
    }
    SaveRefEntry sre;
    sre.m_lSize = ScriptEngine::AllocSize(pAsync);
    sre.m_pAddr = pAsync;
    sre.m_srt = SRT_ASYNCCALL_STRUCT;
    sre.m_pExtra = 0;
    REF res = g_pSaveTable->size();
    LocalVarEntry *pVars = pAsync->m_pLVE;
    g_pSaveTable->push_back(sre);
    (*g_pSavedPointersMap)[pAsync] = res;
    PrepareAsyncCall(pAsync->m_pNext);
    PrepareVariables(pVars);
}

// 0x001ffe68: PrepareMessageCue (532 bytes)
// A message cue and everything chained to it is committed as one save block.
static void PrepareMessageCue(MessageCue *pMessageCue) {
    if (!pMessageCue) {
        return;
    }
    if ((*g_pSavedPointersMap)[pMessageCue]) {
        return;
    }
    SaveRefEntry sre;
    sre.m_lSize = ScriptEngine::AllocSize(pMessageCue);
    sre.m_pAddr = pMessageCue;
    sre.m_srt = SRT_MESSAGECUE;
    sre.m_pExtra = 0;
    REF res = g_pSaveTable->size();
    g_pSaveTable->push_back(sre);
    (*g_pSavedPointersMap)[pMessageCue] = res;
    PrepareMessageCue(pMessageCue->m_pLast);
    PrepareMessageCue(pMessageCue->m_pNext);
}

static void PrepareVariables(LocalVarEntry *pVars);
static void PrepareAsyncCall(AsyncCall_Struct *pAsync);
static void PrepareMessageCue(MessageCue *pMessageCue);
static void PrepareStateVariables(ScriptState *pSS);
static void PrepareScriptVariables(ScriptState *pSS);

// 0x0020007c: PrepareScriptState (580 bytes)
static void PrepareScriptState(ScriptState *pSS) {
    if (!pSS) {
        return;
    }
    if ((*g_pSavedPointersMap)[pSS]) {
        return;
    }
    REF res = g_pSaveTable->size();
    SaveRefEntry sre = { pSS, sizeof(ScriptState), SRT_SCRIPTSTATE, 0 };
    g_pSaveTable->push_back(sre);
    (*g_pSavedPointersMap)[pSS] = res;
    PrepareScriptState(pSS->m_pAlienCall);
    PrepareVariables(pSS->m_pVariables);
    PrepareAsyncCall(pSS->m_pAsyncCall);
    if (pSS->m_pAsyncCall) {
        PrepareAsyncCall(pSS->m_pAsyncCallLast);
    }
    PrepareMessageCue(pSS->m_pMessageCue);
    PrepareStateVariables(pSS);
    PrepareScriptVariables(pSS);
}

// 0x002002c0: ZScriptC::CopyData (8 bytes)
void ZScriptC::CopyData(ZEventBase *pSource) {}

// 0x002002c8: ZScriptC::FindScript (284 bytes)
// Lookup flattens path separators to underscores and folds case, so a script
// may be named by any spelling of its file name. The mangled name carries one
// argument, so the lookup is a static member rather than a method.

const SCRIPTCREATOR *ZScriptC::FindScript(const char *name) {
    if (!ScriptsPtr) {
        return 0;
    }
    int lLength = strlen(name);
    char *pFlattened = static_cast<char *>(__builtin_alloca(lLength + 1));
    int lIndex = 0;
    for (; lIndex < lLength; lIndex++) {
        char cChar = name[lIndex];
        if (cChar == '/' || cChar == '\\') {
            cChar = '_';
        }
        pFlattened[lIndex] = cChar;
    }
    pFlattened[lLength] = 0;
    for (lIndex = 1; ScriptsPtr[lIndex]; lIndex++) {
        if (!strcasecmp(pFlattened, ScriptsPtr[lIndex]->m_pName)) {
            return ScriptsPtr[lIndex];
        }
    }
    return 0;
}

// 0x002003e4: ZScriptC::CreateScript (312 bytes)
// A new thread starts from the creator's state table: the state info, the root
// state, its state and script variable blocks and the run controller's local
// variables all come out of script memory, and anything already taken is
// returned when a later block cannot be allocated.
ScriptStateInfo *ZScriptC::CreateScript(const SCRIPTCREATOR *pScriptCreator) {
    REF rThis = m_pBaseGeom->GetRef();
    ScriptStateInfo *pScriptStateInfo;
    ScriptState *pScriptState;
    void *stateVariables = 0;
    void *scriptVariables = 0;
    if (!(pScriptStateInfo = static_cast<ScriptStateInfo *>(ScriptEngine::Alloc(sizeof(ScriptStateInfo)))))
        goto failInfo;
    if (!(pScriptState = static_cast<ScriptState *>(ScriptEngine::Alloc(sizeof(ScriptState)))))
        goto failState;
    if (pScriptCreator->m_lStateVariablesSize) {
        if (!(stateVariables = ScriptEngine::Alloc(pScriptCreator->m_lStateVariablesSize)))
            goto failStateVariables;
    }
    if (pScriptCreator->m_lScriptVariablesSize) {
        if (!(scriptVariables = ScriptEngine::Alloc(pScriptCreator->m_lScriptVariablesSize)))
            goto failScriptVariables;
    }
    pScriptState->m_pCreator = pScriptCreator;
    pScriptState->m_pScriptVariables = scriptVariables;
    pScriptState->m_pStateVariables = stateVariables;
    pScriptState->m_pAsyncCall = 0;
    pScriptState->m_rThis = rThis;
    pScriptState->m_pStateController = pScriptCreator->m_pStateController;
    pScriptState->m_pVariables = static_cast<LocalVarEntry *>(ScriptEngine::Alloc(sizeof(LocalVarEntry)));
    pScriptState->m_pFunctionsVirtualTable = pScriptCreator->m_pStateController->m_pFunctionsVirtualTable;
    if (!pScriptState->m_pVariables)
        goto failVariables;
    pScriptState->m_Flags = SSF_INITIAL;
    memset(pScriptState->m_pVariables, 0, sizeof(LocalVarEntry));
    pScriptStateInfo->m_pRootScriptState = pScriptState;
    pScriptStateInfo->m_pCurrentScriptState = pScriptState;
    return pScriptStateInfo;
failVariables:
    ScriptEngine::Free(scriptVariables);
failScriptVariables:
    ScriptEngine::Free(stateVariables);
failStateVariables:
    ScriptEngine::Free(pScriptState);
failState:
    ScriptEngine::Free(pScriptStateInfo);
failInfo:
    return 0;
}

// 0x0020051c: ZScriptC::GetRootScriptState (32 bytes)
ScriptState *ZScriptC::GetRootScriptState() {
    ScriptState *pRootState = 0;
    if (m_pScheduleEvent) {
        ScriptStateInfo *pInfo = static_cast<ScriptStateInfo *>(m_pScheduleEvent->m_pStoredStack);
        if (pInfo) {
            pRootState = pInfo->m_pRootScriptState;
        }
    }
    return pRootState;
}

// 0x0020053c: ScriptSendCommand (572 bytes)
// Every event attached to the geom's control-routine list is a script object;
// only the ones whose event name is "ScriptC" receive the command.

void ScriptSendCommand(ZGEOM *pGeom, ZMSG msg, void *pData) {
#if !defined(OPENBLOOD_TARGET_PS2)
    // A geom without extra data has no event list at all. The expression below
    // is a pointer to its offset, which is never null, so the original relies on
    // every command target owning events; natively a bad REF from a script (or a
    // corrupted payload) must not take the process down.
    if (!pGeom->pExData) {
        return;
    }
#endif
    if (&pGeom->pExData->_Events) {
        ZGeomEventListBuffers::ValueRun Run;
        pGeom->pExData->_Events.InitValueRun(Run);
        REF Ref = pGeom->pExData->_Events.GetValueFromValueRun(Run);
        while (Run.m_bFin != true) {
            ZEventBase *pEvent = ZEventBuffer::Instance().ConvEventRefToPtr(Ref);
            if (pEvent) {
                if (pEvent->EventName() && !strcmp(pEvent->EventName(), "ScriptC")) {
                    pEvent->Command(msg, pData);
                }
            }
            pGeom->pExData->_Events.NextValueRun(Run);
            Run.m_bRunRemove = false;
            Ref = pGeom->pExData->_Events.GetValueFromValueRun(Run);
        }
    }
}

// 0x00200778: ScriptEngine::TerminateThread (28 bytes)
void ScriptEngine::TerminateThread(ScriptState *pSS) {
    if (pSS) {
        pSS->m_Flags |= SSF_TERMINATED;
    }
}

// 0x00200794: ScriptEngine::GetPriority (36 bytes)
int ScriptEngine::GetPriority(ScriptState *pSS) {
    int lPriority = 0;
    if (pSS) {
        ZScheduledScript *pThread = pSS->m_pThreadInfo;
        if (pThread) {
            lPriority = pThread->m_lPriority;
        }
    }
    return lPriority;
}

// 0x002007b8: ScriptEngine::SetPriority (60 bytes)
void ScriptEngine::SetPriority(ScriptState *pSS, int lPriority) {
    if (pSS) {
        ZScheduledScript *pThread = pSS->m_pThreadInfo;
        if (pThread) {
            if (lPriority > 15) {
                lPriority = 15;
            }
            pThread->SetPriority(lPriority);
        }
    }
}

// 0x002007f4: ScriptEngine::ResumeThread (52 bytes)
void ScriptEngine::ResumeThread(ScriptState *pSS) {
    if (pSS) {
        ZScheduledScript *pThread = pSS->m_pThreadInfo;
        if (pThread) {
            pThread->Sleep(SCHEDULE_RUN_NOW);
        }
    }
}

// 0x00200828: ScriptEngine::StopThread (60 bytes)
void ScriptEngine::StopThread(ScriptState *pSS) {
    if (pSS) {
        ZScheduledScript *pThread = pSS->m_pThreadInfo;
        if (pThread) {
            pThread->Sleep(SCHEDULE_STOPPED);
        }
    }
}

// The first script event on the geom whose creator chain names the wanted
// script type decides the answer; its event reference is what callers keep.
bool strscriptccmp(const char *s1, const char *s2);

// 0x00200864: ScriptEngine::FindScriptStateByRef (580 bytes)
REF ScriptEngine::FindScriptStateByRef(REF GeomRef, const char *pScriptType) {
    ZGEOM *pGeom = ZGEOM::RefToPtr(GeomRef);
    if (pGeom && pGeom->ChkEvents()) {
        if (&pGeom->pExData->_Events) {
            ZGeomEventListBuffers::ValueRun RRun;
            pGeom->pExData->_Events.InitValueRun(RRun);
            REF Ref = pGeom->pExData->_Events.GetValueFromValueRun(RRun);
            while (RRun.m_bFin != true) {
                ZScriptC *pScript = static_cast<ZScriptC *>(ZEventBuffer::Instance().ConvEventRefToPtr(Ref));
                if (pScript) {
                    if (pScript->EventName() && !strcmp(pScript->EventName(), "ScriptC")) {
                        ScriptState *pSS = pScript->GetRootScriptState();
                        if (pSS) {
                            const SCRIPTCREATOR *pSC = pSS->m_pCreator;
                            while (pSC) {
                                if (strscriptccmp(pSC->m_pName, pScriptType)) {
                                    return pScript->m_Ref;
                                }
                                pSC = pSC->m_pParentCreator;
                            }
                        }
                    }
                }
                pGeom->pExData->_Events.NextValueRun(RRun);
                RRun.m_bRunRemove = false;
                Ref = pGeom->pExData->_Events.GetValueFromValueRun(RRun);
            }
        }
    }
    return 0;
}

// 0x00200aa8: ScriptEngine::GetAlienScriptState (64 bytes)
ScriptState *ScriptEngine::GetAlienScriptState(REF rAlien) {
    if (rAlien) {
        ZEventBase *pEvent = ZEventBuffer::Instance().ConvEventRefToPtr(rAlien);
        if (pEvent) {
            return static_cast<ZScriptC *>(pEvent)->GetRootScriptState();
        }
    }
    return 0;
}

// 0x00200ae8: ScriptEngine::GetAlienVirtualTableEntry (68 bytes)
// Script bytecode reaches an alien state's function-controller table by byte
// offset, so the offset is applied to the table bytes before the entry is read.
const FUNCTIONCONTROLLER *ScriptEngine::GetAlienVirtualTableEntry(REF rAlien, int lOffset) {
    ScriptState *pState = GetAlienScriptState(rAlien);
    if (pState) {
        const void *pVirtualTable = pState->m_pFunctionsVirtualTable;
        if (pVirtualTable) {
            return *reinterpret_cast<const FUNCTIONCONTROLLER *const *>(
                static_cast<const char *>(pVirtualTable) + lOffset);
        }
    }
    return 0;
}

// 0x00200b2c: ScriptEngine::GetRootScriptStateRef (12 bytes)
REF ScriptEngine::GetRootScriptStateRef() {
    return s_CurrentRootScriptCRef;
}

// 0x00200b38: ScriptEngine::SendCommand (116 bytes)
void ScriptEngine::SendCommand(REF Ref, ZMSG msg, void *pData, REF rCaller) {
    ZGEOM *pTarget = ZGEOM::RefToPtr(Ref);
    ZGEOM *pCaller = ZGEOM::RefToPtr(rCaller);
    if (pTarget) {
        pTarget->SendCommand(msg, pData, pCaller);
    }
}

// 0x00200bac: ScriptEngine::SendScriptCommand (552 bytes)
// The command reaches every script event on the target geom's control-routine
// list. The caller reference is resolved but a script event command carries no
// caller argument, so only the lookup side effect remains.
void ScriptEngine::SendScriptCommand(REF Ref, ZMSG msg, void *pData, REF rCaller) {
    if (Ref) {
        ZGEOM *pGeom = ZGEOM::RefToPtr(Ref);
#if !defined(OPENBLOOD_TARGET_PS2)
        if (pGeom && !pGeom->pExData) {
            return;
        }
#endif
        if (pGeom) {
            ZGEOM::RefToPtr(rCaller);
            if (&pGeom->pExData->_Events) {
                ZGeomEventListBuffers::ValueRun RRun;
                pGeom->pExData->_Events.InitValueRun(RRun);
                REF R = pGeom->pExData->_Events.GetValueFromValueRun(RRun);
                while (RRun.m_bFin != true) {
                    ZEventBase *pEvent = ZEventBuffer::Instance().ConvEventRefToPtr(R);
                    if (pEvent) {
                        if (pEvent->EventName() && !strcmp(pEvent->EventName(), "ScriptC")) {
                            pEvent->Command(msg, pData);
                        }
                    }
                    pGeom->pExData->_Events.NextValueRun(RRun);
                    RRun.m_bRunRemove = false;
                    R = pGeom->pExData->_Events.GetValueFromValueRun(RRun);
                }
            }
        }
    }
}

// 0x0044a9d4: std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::insert_unique (1316 bytes)

// 0x0044aef8: znew_placement<ZOffsetAlloc, int, int, int, ZOffsetAlloc::ZLink*> (48 bytes)
template <class T, class T0, class T1, class T2, class T3>
T *znew_placement(void *p, T0 p0, T1 p1, T2 p2, T3 p4) {
    return new (p) T(p0, p1, p2, p4);
}

template ZOffsetAlloc *znew_placement<ZOffsetAlloc, int, int, int, ZOffsetAlloc::ZLink *>(
    void *, int, int, int, ZOffsetAlloc::ZLink *);

// 0x0044af28: std::_Rb_tree<void*, std::pair<void* const, unsigned int>, std::_Select1st<std::pair<void* const, unsigned int> >, std::less<void*>, PrivateAllocator<std::pair<void const*, unsigned int>, ISaveMemoryManager> >::insert_unique (692 bytes)

// 0x0044b1dc: std::_Rb_tree<void*, std::pair<void* const, unsigned int>, std::_Select1st<std::pair<void* const, unsigned int> >, std::less<void*>, PrivateAllocator<std::pair<void const*, unsigned int>, ISaveMemoryManager> >::_M_erase (116 bytes)

// 0x0044b250: znew_placement<std::map<void*, unsigned int, std::less<void*>, PrivateAllocator<std::pair<void const*, unsigned int>, ISaveMemoryManager> > > (112 bytes)
template SaveTableMap *znew_placement<SaveTableMap>(void *);

// 0x0044b2c0: znew_placement<std::vector<SaveRefEntry, PrivateAllocator<SaveRefEntry, ISaveMemoryManager> > > (40 bytes)
template SaveTableVector *znew_placement<SaveTableVector>(void *);

// 0x0044b2e8: std::vector<SaveRefEntry, PrivateAllocator<SaveRefEntry, ISaveMemoryManager> >::_M_insert_overflow (556 bytes)

// 0x0044b514: std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::insert_unique (464 bytes)

// 0x0044b6e4: std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::_M_insert (408 bytes)

// 0x0044b87c: std::_Rb_tree<void*, std::pair<void* const, unsigned int>, std::_Select1st<std::pair<void* const, unsigned int> >, std::less<void*>, PrivateAllocator<std::pair<void const*, unsigned int>, ISaveMemoryManager> >::insert_unique (296 bytes)

// 0x0044b9a4: std::_Rb_tree<void*, std::pair<void* const, unsigned int>, std::_Select1st<std::pair<void* const, unsigned int> >, std::less<void*>, PrivateAllocator<std::pair<void const*, unsigned int>, ISaveMemoryManager> >::_M_insert (340 bytes)

// 0x0044baf8: ZScriptC::GetProperties (12 bytes)
const ZPropertyInfo &ZScriptC::GetProperties() const {
    return Info;
}

// 0x0044bb04: std::allocator<std::_Rb_tree_node<std::pair<zstring const, char const*> > >::deallocate (40 bytes)
// Debug signature: void std::allocator<std::_Rb_tree_node<std::pair<zstring const, char const*> > >::deallocate(/* a0 4 */ const allocator<std::_Rb_tree_node<std::pair<const zstring, const char*> > > *this, /* a1 5 */ _Rb_tree_node<std::pair<const zstring, const char*> > *__p, /* a2 6 */ size_t __n)
INCLUDE_ASM("asm/nonmatchings/engine/eventsbase/scriptc/0044bb04.s", ob_0044bb04);

// 0x0044bb2c: std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::clear (80 bytes)
// Debug signature: void std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::clear(/* s0 16 */ const _Rb_tree<zstring,std::pair<const zstring, const char*>,std::_Select1st<std::pair<const zstring, const char*> >,std::less<zstring>,std::allocator<std::pair<const zstring, const char*> > > *this)
INCLUDE_ASM("asm/nonmatchings/engine/eventsbase/scriptc/0044bb2c.s", ob_0044bb2c);

// 0x0044bb7c: std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::_M_lower_bound (184 bytes)

// 0x0044bc34: std::_Rb_tree<void*, std::pair<void* const, unsigned int>, std::_Select1st<std::pair<void* const, unsigned int> >, std::less<void*>, PrivateAllocator<std::pair<void const*, unsigned int>, ISaveMemoryManager> >::_M_lower_bound (68 bytes)

// 0x0044bc78: strscriptccmp (88 bytes)
// Script names compare with case folded and a dot read as a path separator, so
// "Scripts/Foo.SC" and "scripts_foo_sc" name the same script. The walk stops at
// the end of the first name, which makes a prefix comparison count as a match.
bool strscriptccmp(const char *s1, const char *s2) {
    const char cFoldedDot = '.' & ~0x20;
    for (int p = 0;; p++) {
        char c1 = s1[p];
        if (!c1) {
            return true;
        }
        char c2 = s2[p] & ~0x20;
        c1 &= ~0x20;
        if (c1 == cFoldedDot) {
            c1 = '_';
        }
        if (c2 == cFoldedDot) {
            c2 = '_';
        }
        if (c1 != c2) {
            return false;
        }
    }
}

// 0x0044bcd0: std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::_M_erase (108 bytes)
// Debug signature: void std::_Rb_tree<zstring, std::pair<zstring const, char const*>, std::_Select1st<std::pair<zstring const, char const*> >, std::less<zstring>, std::allocator<std::pair<zstring const, char const*> > >::_M_erase(/* t7 15 */ const _Rb_tree<zstring,std::pair<const zstring, const char*>,std::_Select1st<std::pair<const zstring, const char*> >,std::less<zstring>,std::allocator<std::pair<const zstring, const char*> > > *this, /* a0 4 */ _Rb_tree_node<std::pair<const zstring, const char*> > *__x)
INCLUDE_ASM("asm/nonmatchings/engine/eventsbase/scriptc/0044bcd0.s", ob_0044bcd0);

// 0x0044bd3c: PrivateAllocator<SaveRefEntry, ISaveMemoryManager>::deallocate (48 bytes)
template void PrivateAllocator<SaveRefEntry, ISaveMemoryManager>::deallocate(SaveRefEntry *__p,
    unsigned int __n) const;

// 0x0044bd6c: ZFactoryProducer<ZScriptC>::Create (92 bytes)
template ZBaseConRout *ZFactoryProducer<ZScriptC>::Create(ZROUTCLASSINFO &);

