// The blood splatters' port behaviour, kept out of the game source (port/overrides.json,
// docs/development/port/overrides.md): the running blood spreads as far per second
// at any frame rate (docs/guide/frame-rate.md).
#include "engine/geomsextend/zfactoryproducer.h"
#include "openblood/replaceable.h"
#include "engine/geomsbase/zprojectmarks.h"
#include "engine/drawing/renderdrawbase.h"
#include "engine/fysix/fysix_vector.h"
#include "engine/system/debugbreak.h"
#include "engine/system/abs.h"
#include "engine/system/sysinterface.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/eventsbase/checkvisible.h"
#include "engine/eventsbase/coli.h"
#include "engine/serializerlib/serializerstream.h"
#include "engine/geomsbase/zroom.h"
#include "engine/globals/globals.h"
#include "engine/enginedata/gamedata.h"
#include "engine/drawing/old/zoldgeometrydecal.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/enginedata/geombuffer.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/system/minmaxoperator.h"
#include "engine/zstdlib/zmath.h"
#include "engine/geomsbase/bloodeffects.h"
#include "engine/drawing/_ps2/zprimcontrolps2.h"

uint32 BloodLimit::ExtraPrimBytes()
{
    return 2 * BloodSplatterLimit() * BytesPerPrim;
}

void ZBloodSplatters::ConfigureSplatterLimit()
{
    const uint32 limit = BloodSplatterLimit();
    if (!limit || !m_lMaxNrMarks || m_lMaxNrMarks > BloodLimit::SaveSlots || m_lActiveLimit)
        return;

    // Both the original and converted scenes provide a writable strip template.
    // Share its immutable chunk layout, but give each projection independent
    // vertices, UVs (including packed normals) and draw state. Allocations from
    // the back of the scene prim buffer are transient and never enter a save.
    ZPrimControlBase &control = *g_pRenderDll->m_pPrimControl;
    const auto *source = static_cast<const SPrimStripsPS2 *>(control.GetPrimData(m_PreCalcPrims[0]));
    if (!source || source->lType != PRIMTYPE_STRIPS || !source->lNrChunks)
        return;
    const auto *chunks = static_cast<const ZPrimChunk *>(control.GetPrimData(source->lPrimChunks));
    const void *vertices = control.GetPrimData(source->lVertices);
    const void *uvs = control.GetPrimData(source->lUVCds);
    if (!chunks || !vertices || !uvs)
        return;
    uint32 vertexBytes = 0, uvBytes = 0;
    for (uint32 i = 0; i < source->lNrChunks; ++i) {
        vertexBytes += 16 * chunks[i].m_lDMAVertexSize;
        uvBytes += 16 * chunks[i].m_lDMAUVSize;
    }

    // The engine masks queue indices, so the queue must be a power of two
    // with an empty slot. The extra prims also cover multi-surface splatters.
    struct alignas(16) StripRecord {
        SPrimStripsPS2 strip;
    };
    const uint32 capacity = 2 * limit;
    const uint32 extra = capacity - m_lMaxNrMarks;
    const auto available = g_pRenderDll->m_pCurrentPrimBufferBack - g_pRenderDll->m_pCurrentPrimBuffer;
    if (!vertexBytes || !uvBytes || vertexBytes + uvBytes + sizeof(StripRecord) > BloodLimit::BytesPerPrim ||
        available < static_cast<int32>(extra * BloodLimit::BytesPerPrim) ||
        g_lPrimHandleToPointerFreeFront + 3 * extra > g_lPrimHandleToPointerFreeBack + 1)
        return;

    for (uint32 i = 0; i < m_lMaxNrMarks; ++i)
        m_SplatterPrims[i] = m_PreCalcPrims[i];
    for (uint32 i = m_lMaxNrMarks; i < capacity; ++i) {
        StripRecord copy = { *source };
        copy.strip.lVertices = control.AddPrimDataUnique(vertices, vertexBytes, false);
        copy.strip.lUVCds = control.AddPrimDataUnique(uvs, uvBytes, false);
        m_SplatterPrims[i] = control.AddPrimDataUnique(&copy, sizeof(copy), false);
    }
    m_PrimsArray = m_SplatterPrims;
    m_lMaxNrMarks = capacity;
    m_lActiveLimit = limit;
}

// Port copy of ZBloodSplatters::ClassFrameUpdate (src/engine/geomsbase/zprojectmarks.cpp, 0x0018f3a8).
void ZBloodSplatters::ClassFrameUpdate()
{
    m_fRunMarkMultiplier = BloodSlideMultiplier(g_pSysInterface->DeltaFrameTime);
    ZProjectMarks::ClassFrameUpdate();
    if (!m_bLoadedDecalsRestored)
        RestoreLoadedMarks();
}
