// Checks the reader of mods' animation files (port/engine/mods/_sdl/modanimfile.cpp)
// and that the engine's decoder (src/engine/animation/streampacker.cpp) gets
// out of a file what tools/port/scene/anim_file.py put into it. The file,
// mod_animation_data.h, moves an invented person; mod_animation_test.py writes it.

#include "engine/mods/_sdl/modanimfile.h"
#include "engine/animation/streampacker.h"
#include "engine/system/_sdl/portbytes.h"
#include "mod_animation_data.h"
#include "stream_packer_stubs.h"
#include <math.h>
#include <string.h>

static int s_lFailures;

#define CHECK(condition) Check(condition, #condition, __LINE__)

static bool Check(bool bOk, const char *pszWhat, int lLine) {
    if (!bOk) {
        fprintf(stderr, "mod_animations_test.cpp:%d: %s\n", lLine, pszWhat);
        s_lFailures++;
    }
    return bOk;
}

// Exactly as long as asked for, so that a sanitizer sees every step past the end.
class CBytes {
public:
    explicit CBytes(size_t lSize = 0, const uint8 *pFrom = 0)
        : m_pData(0), m_lSize(0) {
        Set(lSize, pFrom);
    }
    ~CBytes() { free(m_pData); }
    void Set(size_t lSize, const uint8 *pFrom) {
        free(m_pData);
        m_lSize = lSize;
        m_pData = static_cast<uint8 *>(calloc(lSize ? lSize : 1, 1));
        if (pFrom && lSize)
            memcpy(m_pData, pFrom, lSize);
    }
    uint8 *Data() { return m_pData; }
    size_t Size() const { return m_lSize; }
    uint8 &operator[](size_t i) { return m_pData[i]; }

private:
    CBytes(const CBytes &);
    CBytes &operator=(const CBytes &);
    uint8 *m_pData;
    size_t m_lSize;
};

enum {
    MAX_IDS = 1024,
    MAX_CHANNELS = 255,
    CHANNEL_FLOATS = 12,        // DePackVector writes up to this many for one channel
    SCENE_BONE = 200,
    SCENE_POSE = 9
};

// One channel's values at a frame: a quaternion, a position after it, or a float.
static bool Decode(CBytes &Stream, int32 lFrames, float fFrame, int32 lId, float *pfOut) {
    static int16 s_awPlaces[MAX_IDS];
    static float s_afOut[MAX_CHANNELS * CHANNEL_FLOATS + CHANNEL_FLOATS];
    for (int i = 0; i < MAX_IDS; i++)
        s_awPlaces[i] = -1;
    int lCount = 0;
    bool bFound = false;
    for (int c = 0; c < Stream[0]; c++) {
        const uint32 lChannel = PortReadU16LE(&Stream[1 + 2 * c]);
        if (!CHECK(lChannel < MAX_IDS))
            return false;
        if (s_awPlaces[lChannel] < 0)
            s_awPlaces[lChannel] = static_cast<int16>(CHANNEL_FLOATS * lCount++);
        bFound |= static_cast<int32>(lChannel) == lId;
    }
    StreamPacker::DePackVector(Stream.Data(), lFrames, fFrame, s_awPlaces, s_afOut, 65535);
    if (bFound)
        memcpy(pfOut, s_afOut + s_awPlaces[lId], CHANNEL_FLOATS * sizeof(float));
    return bFound;
}

// The scene of this test knows the feather and one of the two faces.
static int32 FindId(void *, bool bPose, const char *pszName) {
    if (bPose)
        return strcmp(pszName, "TEST_SMILE") ? -1 : SCENE_POSE;
    return strcmp(pszName, "TEST_FEATHER") ? -1 : SCENE_BONE;
}

static void CopyStream(const SModAnimFile &File, const SModAnimClip &Clip, int32 lStream, CBytes *pOut) {
    // The bit reader takes three bytes at a time; in the game other streams or padding follow.
    pOut->Set(Clip.alSizes[lStream] + 4, 0);
    ModAnimFileCopyStream(&File, &Clip, lStream, pOut->Data(), FindId, 0);
}

static void TestValues() {
    SModAnimFile File;
    if (!CHECK(ModAnimFileOpen(s_aFile, sizeof(s_aFile), &File)) || !CHECK(File.lCount == 2))
        return;
    SModAnimClip aClips[2];
    CBytes aStreams[2][MOD_ANIM_STREAMS];
    for (int i = 0; i < 2; i++) {
        if (!CHECK(ModAnimFileClip(&File, i, &aClips[i])))
            return;
        for (int k = 0; k < MOD_ANIM_STREAMS; k++) {
            if (aClips[i].apStreams[k])
                CopyStream(File, aClips[i], k, &aStreams[i][k]);
        }
    }
    CHECK(!strcmp(aClips[0].pszName, "bow") && !strcmp(aClips[1].pszName, "nod"));
    CHECK(aClips[0].lFrames == 19 && aClips[1].lFrames == 2);
    CHECK(aClips[0].lStates == 0x00f && aClips[1].lStates == 0x004);
    CHECK(!aClips[0].bUpperBody && aClips[1].bUpperBody);
    CHECK(aClips[0].bMoves && !aClips[1].bMoves);
    CHECK(aClips[0].fBlendFrames == 5.0f);
    CHECK(fabsf(aClips[0].vCycle[0] - 30.0f) < 1e-3f && fabsf(aClips[0].vCycle[2] + 140.0f) < 1e-3f);
    CHECK(!aClips[1].apStreams[MOD_ANIM_BONES] && !aClips[1].apStreams[MOD_ANIM_GROUND] && !aClips[1].apStreams[MOD_ANIM_POSE]);

    double dWorst = 0;
    for (const SRow &Row : s_aRows) {
        int32 lId = Row.lId;
        // The file counts its own bones and faces; the scene has them elsewhere or not at all.
        if (Row.lStream == MOD_ANIM_BONES && lId >= 60)
            lId = SCENE_BONE;
        if (Row.lStream == MOD_ANIM_POSE)
            lId = lId == 0 ? static_cast<int32>(SCENE_POSE) : static_cast<int32>(MOD_ANIM_NO_POSE);
        float afValues[CHANNEL_FLOATS];
        if (!CHECK(Decode(aStreams[Row.lClip][Row.lStream], aClips[Row.lClip].lFrames, static_cast<float>(Row.lFrame), lId, afValues)))
            continue;
        // A quaternion and its opposite are the same turn.
        float fSign = 1.0f;
        if (Row.lValues >= 4) {
            float fDot = 0;
            for (int i = 0; i < 4; i++)
                fDot += afValues[i] * Row.afValues[i];
            fSign = fDot < 0 ? -1.0f : 1.0f;
        }
        for (int i = 0; i < Row.lValues; i++) {
            const double dError = fabs(afValues[i] * (i < 4 ? fSign : 1.0f) - Row.afValues[i]);
            dWorst = dError > dWorst ? dError : dWorst;
        }
    }
    printf("%d rows, largest difference %g\n", static_cast<int>(sizeof(s_aRows) / sizeof(s_aRows[0])), dWorst);
    CHECK(dWorst < 2e-4);

    // Half way between two frames lies half way between their places.
    float aafGround[3][CHANNEL_FLOATS];
    for (int i = 0; i < 3; i++)
        CHECK(Decode(aStreams[0][MOD_ANIM_GROUND], 19, 7.0f + 0.5f * i, 56, aafGround[i]));
    for (int i = 4; i < 7; i++)
        CHECK(fabsf(aafGround[1][i] - 0.5f * (aafGround[0][i] + aafGround[2][i])) < 1e-3f);
}

static CBytes s_File;
static size_t s_lDatabase;      // where chunk 4's words start

static uint8 *HeaderField(int32 lClip, int32 lField) {
    return &s_File[s_lDatabase + 52 + 0x40 * lClip + lField];
}

static void Reset() {
    SModAnimFile File;
    ModAnimFileOpen(s_aFile, sizeof(s_aFile), &File);
    s_File.Set(sizeof(s_aFile), s_aFile);
    s_lDatabase = File.pDatabase - s_aFile;
}

static bool Refused(int32 lClip, const char *pszWhy) {
    SModAnimFile File;
    SModAnimClip Clip;
    const bool bRefused = ModAnimFileOpen(s_File.Data(), s_File.Size(), &File) && !ModAnimFileClip(&File, lClip, &Clip) && strstr(File.szError, pszWhy);
    if (!bRefused)
        fprintf(stderr, "expected '%s', got '%s'\n", pszWhy, File.szError);
    Reset();
    return bRefused;
}

static void TestRefusals() {
    Reset();
    PortWriteU16LE(HeaderField(1, 0x04), 1);
    CHECK(Refused(1, "fewer than 2 frames"));
    HeaderField(0, 0x08)[3] |= 0x04;                    // HEADERMASK_DiscreteFrames
    CHECK(Refused(0, "stored in a way"));
    // The head's quaternions as floats would leave the state they are written to half set.
    const size_t lStream = s_lDatabase + 52 + 2 * 0x40 + PortReadU32LE(HeaderField(1, 0x10));
    CHECK(s_File[lStream] == 2);
    PortWriteU16LE(&s_File[lStream + 1], 12);
    CHECK(Refused(1, "wrong type"));
    SModAnimFile File;
    CHECK(!ModAnimFileOpen(s_aFile, 0, &File));
    static const uint8 s_aJunk[64] = { 1, 2, 3 };
    CHECK(!ModAnimFileOpen(s_aJunk, sizeof(s_aJunk), &File));
}

// Reads a damaged file to the end. Anything it accepts must decode within bounds.
static bool Play(CBytes &Data) {
    SModAnimFile File;
    if (!ModAnimFileOpen(Data.Data(), Data.Size(), &File))
        return false;
    for (int32 i = 0; i < File.lCount; i++) {
        SModAnimClip Clip;
        if (!ModAnimFileClip(&File, i, &Clip))
            continue;
        for (int32 k = 0; k < MOD_ANIM_STREAMS; k++) {
            if (!Clip.apStreams[k])
                continue;
            CBytes Stream;
            CopyStream(File, Clip, k, &Stream);
            float afValues[CHANNEL_FLOATS];
            const float fLast = static_cast<float>(Clip.lFrames - 1);
            for (int f = 0; f < 5; f++)
                Decode(Stream, Clip.lFrames, fLast * 0.25f * static_cast<float>(f), 0, afValues);
        }
    }
    return true;
}

static void TestDamage() {
    int lPlayed = 0;
    for (size_t l = 0; l < sizeof(s_aFile); l++) {
        CBytes Cut(l, s_aFile);
        CHECK(!Play(Cut));
    }
    static const uint8 s_aDamage[] = { 0x01, 0x80, 0xff };
    for (size_t i = 0; i < sizeof(s_aFile); i++) {
        for (uint8 lDamage : s_aDamage) {
            s_File.Set(sizeof(s_aFile), s_aFile);
            s_File[i] ^= lDamage;
            lPlayed += Play(s_File);
        }
    }
    printf("%d of %d damaged files still open\n", lPlayed, static_cast<int>(3 * sizeof(s_aFile)));
}

int main() {
    TestValues();
    TestRefusals();
    TestDamage();
    if (!s_lFailures)
        puts("mod animations ok");
    return s_lFailures ? 1 : 0;
}
