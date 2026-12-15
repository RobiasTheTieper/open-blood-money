#include "engine/drawing/old/_ps2/BoneParentMatPS2.h"
#include "engine/drawing/_ps2/zdmachain.h"
#include "engine/system/_ps2/ps2registers.h"

extern const uint8 MatToParent_Begin[];
extern const uint8 MatToParent_End[];

enum EVu1CodeUpload {
    VU1_CODE_MEMORY = 0x11000000,
    VU1_SOURCE_ALIAS = 0x30000000,
    VU1_SOURCE_ADDRESS_MASK = 0x0fffffff
};

// 0x0028ad34: VU0ExecParentBoneMatsSafe (448 bytes)
void VU0ExecParentBoneMatsSafe(void *pData, void *pParentList, uint32 uNumMats) {
    register uint32 uData __asm__("$4") = reinterpret_cast<uint32>(pData);
    register uint32 uParentList __asm__("$5") = reinterpret_cast<uint32>(pParentList);
    register uint32 uNumMatsLeft __asm__("$6") = uNumMats;
    register uint128 uVal1 __asm__("$11");
    register uint128 uVal2 __asm__("$12");
    register uint128 uVal3 __asm__("$13");
    register uint128 uVal4 __asm__("$14");
    register uint128 uVal5 __asm__("$15");
    __asm__ __volatile__(
        ".set noreorder\n\t"
        "mtsah $0, 2\n\t"
        "nop\n\t"
        "nop\n\t"
        "vcallms 0x150\n\t"
        "mtsah $0, 2\n\t"
        "qmtc2 $0, $vf26\n\t"
        "daddu $10, %[data], $0\n\t"
        "qmtc2 $0, $vf27\n\t"
        "daddu $11, %[parentList], $0\n\t"
        "qmtc2 $0, $vf29\n\t"
        "daddu $12, %[numMats], $0\n\t"
        "qmtc2 $0, $vf28\n\t"
        "addiu $8, $0, 2\n\t"
        "mtc1 $8, $f4\n\t"
        "daddu $8, %[data], $0\n\t"
        "addiu %[data], %[data], 0x30\n\t"
        "cvt.s.w $f4, $f4\n\t"
        "lqc2 $vf5, 0x0(%[data])\n\t"
        "lqc2 $vf6, 0x10(%[data])\n\t"
        "vcallms 0x168\n\t"
        "lw $15, 0x0(%[parentList])\n\t"
        "addu $15, $8, $15\n\t"
        "lq $13, 0x0($15)\n\t"
        "lq $11, 0x10($15)\n\t"
        "qfsrv $12, $0, $13\n\t"
        "lq $14, 0x20($15)\n\t"
        "daddu $12, $11, $0\n\t"
        "pexew $12, $12\n\t"
        "nop\n\t"
        "pexcw $12, $12\n\t"
        "qmtc2 $13, $vf3\n\t"
        "pcpyud $11, $11, $0\n\t"
        "qmtc2 $12, $vf2\n\t"
        "pcpyld $11, $14, $11\n\t"
        "qmtc2 $11, $vf1\n\t"
        "qfsrv $14, $0, $14\n\t"
        "qmtc2 $14, $vf4\n\t"
        "vcallms 0x200\n\t"
        "nop\n\t"
        "addiu %[numMats], %[numMats], -1\n\t"
        "addiu %[data], %[data], 0x30\n\t"
        "beqz %[numMats], 2f\n\t"
        "addiu %[parentList], %[parentList], 0x4\n\t"
        "1:\n\t"
        "lqc2 $vf5, 0x0(%[data])\n\t"
        "nop\n\t"
        "lqc2 $vf6, 0x10(%[data])\n\t"
        "nop\n\t"
        "vcallms 0x168\n\t"
        "lw $15, 0x0(%[parentList])\n\t"
        "qmfc2 $13, $vf28\n\t"
        "nop\n\t"
        "qmfc2 $11, $vf26\n\t"
        "nop\n\t"
        "qmfc2 $12, $vf27\n\t"
        "nop\n\t"
        "sq $13, -0x30(%[data])\n\t"
        "qfsrv $13, $0, $12\n\t"
        "sw $12, -0x24(%[data])\n\t"
        "pcpyld $13, $11, $13\n\t"
        "qmfc2 $14, $vf29\n\t"
        "pcpyud $11, $11, $0\n\t"
        "mtsah $0, 6\n\t"
        "addu $15, $8, $15\n\t"
        "sq $13, -0x20(%[data])\n\t"
        "qfsrv $14, $14, $14\n\t"
        "lq $13, 0x0($15)\n\t"
        "por $14, $14, $11\n\t"
        "lq $11, 0x10($15)\n\t"
        "mtsah $0, 2\n\t"
        "sq $14, -0x10(%[data])\n\t"
        "qfsrv $12, $0, $13\n\t"
        "lq $14, 0x20($15)\n\t"
        "daddu $12, $11, $0\n\t"
        "pexew $12, $12\n\t"
        "nop\n\t"
        "pexcw $12, $12\n\t"
        "qmtc2 $13, $vf3\n\t"
        "pcpyud $11, $11, $0\n\t"
        "qmtc2 $12, $vf2\n\t"
        "pcpyld $11, $14, $11\n\t"
        "nop\n\t"
        "qfsrv $14, $0, $14\n\t"
        "qmtc2 $11, $vf1\n\t"
        "nop\n\t"
        "qmtc2 $14, $vf4\n\t"
        "vcallms 0x200\n\t"
        "nop\n\t"
        "addiu %[numMats], %[numMats], -1\n\t"
        "addiu %[data], %[data], 0x30\n\t"
        "bnez %[numMats], 1b\n\t"
        "addiu %[parentList], %[parentList], 0x4\n\t"
        "2:\n\t"
        "qmfc2.i $13, $vf28\n\t"
        "qmfc2 $11, $vf26\n\t"
        "qmfc2 $12, $vf27\n\t"
        "sq $13, -0x30(%[data])\n\t"
        "qfsrv $13, $0, $12\n\t"
        "sw $12, -0x24(%[data])\n\t"
        "pcpyld $13, $11, $13\n\t"
        "qmfc2 $14, $vf29\n\t"
        "pcpyud $11, $11, $0\n\t"
        "mtsah $0, 6\n\t"
        "addu $15, $8, $15\n\t"
        "sq $13, -0x20(%[data])\n\t"
        "qfsrv $14, $14, $14\n\t"
        "por $14, $14, $11\n\t"
        "sq $14, -0x10(%[data])\n\t"
        "daddu %[data], $10, $0\n\t"
        "daddu %[parentList], $11, $0\n\t"
        "daddu %[numMats], $12, $0\n\t"
        "mtsah $0, 2\n\t"
        ".set reorder\n\t"
        : [data] "+r"(uData), [parentList] "+r"(uParentList), [numMats] "+r"(uNumMatsLeft)
        :
        : "$8", "$10", "$f4", "memory");
}

// 0x0028af18: InitParentBoneDmaSimple (176 bytes)
void InitParentBoneDmaSimple() {
    uint64 iLengthCodeInQuads;
    uint128 *pSrc;
    uint32 uVU0StatusBits;

    while (*reinterpret_cast<volatile uint32 *>(DMA_SPR0_CHCR) & DMA_CHCR_STR) {
    }
    while (*reinterpret_cast<volatile uint32 *>(DMA_SPR1_CHCR) & DMA_CHCR_STR) {
    }
    __asm__ __volatile__("cfc2.i %0, $vi1" : "=r"(uVU0StatusBits));
    volatile uint16 uVU0Status = uVU0StatusBits;
    pSrc = reinterpret_cast<uint128 *>((reinterpret_cast<uint32>(MatToParent_Begin) & VU1_SOURCE_ADDRESS_MASK) | VU1_SOURCE_ALIAS);
    iLengthCodeInQuads = (reinterpret_cast<uint32>(MatToParent_End) - reinterpret_cast<uint32>(MatToParent_Begin) + VU1_QUAD_SIZE - 1) >> 4;
    uint128 *pDst = reinterpret_cast<uint128 *>(VU1_CODE_MEMORY);
    for (int32 i = 0; i < iLengthCodeInQuads; i++) {
        *pDst++ = *pSrc++;
    }
}
