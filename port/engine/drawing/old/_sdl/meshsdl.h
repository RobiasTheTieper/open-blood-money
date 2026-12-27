#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_MESHSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_MESHSDL_H

#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/primdecodesdl.h"

struct SPrims;

enum {
    MESH_UPLOADS_INITIAL = 1024
};

enum EMeshStateSDL {
    MESH_STATE_EMPTY = 0,
    MESH_STATE_READY = 1,
    MESH_STATE_FAILED = 2
};

// Direct3D 12 creates a committed resource for each SDL buffer, and a few
// dozen in one frame are a visible stall. A new view can bring hundreds of
// small meshes into the same frame. Pack them into scene-owned pages and
// bind by base vertex/index.
struct SMeshBufferSDL {
    SDL_GPUBuffer *buffer;
    uint32 capacity; // Bytes reserved for this mesh.
    uint32 first; // Element offset for the draw, not a byte offset.
    bool shared;

    void retire(SDL_GPUDevice *device) const;
};

// Bytes of a pool page.
struct SMeshPoolRangeSDL {
    uint32 page;
    uint32 offset;
    uint32 size;
};

// Storage a mesh gave up. Draws already recorded in that frame's list may
// still read it, so it is reused from the next frame on.
struct SMeshPoolPendingSDL {
    uint32 frame;
    SMeshPoolRangeSDL range;
};

struct SMeshBufferPoolSDL {
    SMeshBufferPoolSDL(SDL_GPUBufferUsageFlags flags, uint32 elementSize)
        : usage(flags), stride(elementSize) {}

    bool upload(SDrawListSDL *list, SMeshBufferSDL &slot, const void *data, uint32 bytes, bool drawn);
    // Gives up the slot's storage when its owner leaves view. Draws already
    // in this frame's list keep working: the pool reuses it from the next
    // frame on, and a buffer of its own is released once the list is submitted.
    void forget(SMeshBufferSDL &slot);
    void clear(SDL_GPUDevice *device);

private:
    uint32 pageBytes() const;
    uint32 alignment() const;
    bool allocate(SDL_GPUDevice *device, uint32 bytes, SMeshBufferSDL &out);
    bool rangeOf(const SMeshBufferSDL &slot, SMeshPoolRangeSDL &range) const;
    void release(const SMeshBufferSDL &slot, uint32 frame);
    void releasePending(uint32 frame);
    void addFree(const SMeshPoolRangeSDL &range);

    SDL_GPUBufferUsageFlags usage;
    uint32 stride;
    // Bounded per scene. Oversize meshes and overflow use dedicated buffers.
    SDL_GPUBuffer *pages[32] = {};
    uint32 count = 0;
    // Free ranges sorted by page and offset, neighbours merged. Without
    // reuse, geometry coming in and out of view filled the pages within
    // seconds and every later mesh got a buffer of its own.
    SMeshPoolRangeSDL *ranges = nullptr;
    uint32 rangeCount = 0;
    uint32 rangeCapacity = 0;
    SMeshPoolPendingSDL *pending = nullptr;
    uint32 pendingCount = 0;
    uint32 pendingCapacity = 0;
    uint32 releasedFrame = 0;
    bool reportedFull = false;
};

// How a mesh's vertex colours are kept: the PS2's bytes (0x80 for 1.0), or for
// the records converted from the PC's data the PC's (0xff), the alpha only
// where it blends the surface (PRIMDECODE_SOURCE_ALPHA). A lit mesh
// (LitMeshVertexBuffer) has the PC's light stream instead, which the draw
// doubles. The draw's colour scale follows it (MaterialColorScale).
enum EMeshColorsSDL {
    MESH_COLORS_PS2,
    MESH_COLORS_PC,
    MESH_COLORS_PC_SOURCE_ALPHA
};

// The kind of a decoded strips record's colours.
uint8 MeshColorsOf(const SPrimDecodeSubMesh *pSubMesh);

struct SMeshSDL {
    const SPrims *pPrim;
    uint8 lState;
    uint8 lColors;                          // EMeshColorsSDL
    uint32 lLastDrawFrame;
    SMeshBufferSDL vertices;
    SMeshBufferSDL indices;
    SPrimDecodeSubMesh *pSubMeshes;
    uint32 lNrSubMeshes;

    bool upload(SDrawListSDL *list, const SDrawVertexSDL *vertexData, uint32 vertexCount, const uint16 *indexData, uint32 indexCount);
};

struct SBufferUploadSDL {
    SDL_GPUBuffer *pBuffer;
    uint32 lOffset;
    uint32 lSize;
    uint32 destination; // Byte offset within the GPU buffer.
    bool bCycle;
};

struct SRetiredMeshBufferSDL;
struct SBufferUploadsSDL {
    SRetiredMeshBufferSDL *pRetired;
    SBufferUploadSDL *pPending;
    uint32 lNrPending;
    uint32 lCapacity;
    uint8 *pStaging;
    uint32 lStagingUsed;
    uint32 lStagingCapacity;
    SDL_GPUTransferBuffer *pTransfer;
    uint32 lTransferCapacity;
};

const SMeshSDL *MeshForDraw(SDrawListSDL *pList, const SPrims *pPrim);
bool MeshQueueUpload(SDrawListSDL *pList, SDL_GPUBufferUsageFlags Usage, const void *pData, uint32 lSize, SDL_GPUBuffer **ppBuffer);
void MeshChanged(const SPrims *pPrim);
void MeshReleaseRetired(SDL_GPUDevice *pDevice, SBufferUploadsSDL *pUploads);
// A cache's buffer goes when the draw list no longer needs it: a draw recorded
// earlier in the frame may still bind it, or an upload queued for the frame
// still write it, and SDL destroyed a buffer released before then while they
// still used it (the crashes at a mission's start in the Vulkan backend's
// VULKAN_INTERNAL_RemoveMemoryUsedRegion). MeshRetireBuffer adds it to the
// retired list MeshRetireInto names, which DrawListReset releases once no
// upload is pending; without one it is released at once.
void MeshRetireInto(SBufferUploadsSDL *pUploads);
void MeshRetireBuffer(SDL_GPUDevice *pDevice, SDL_GPUBuffer *pBuffer);
void MeshCacheClear(SDL_GPUDevice *pDevice);
uint32 MeshCacheGeneration();
uint32 MeshCacheCount();
bool MeshPreparePending(SDrawListSDL *pList);
void MeshUploadPending(SDrawListSDL *pList, SDL_GPUCopyPass *pCopy);
void MeshUploadsFree(SDL_GPUDevice *pDevice, SBufferUploadsSDL *pUploads);

#endif
