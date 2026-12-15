#ifndef OPENBLOOD_INCLUDE_ENGINE_SHARED_VEHICLES_PATHMOVER_H
#define OPENBLOOD_INCLUDE_ENGINE_SHARED_VEHICLES_PATHMOVER_H

#include "openblood/layout.h"

#include "openblood/engine_types.h"
#include "engine/shared/vehicles/basemover.h"

enum ETurnState {
    eStrait = 0,
    eTurnDetected = 1,
    eMovingToTurn = 2,
    eTurning = 3,
    eTurnDone = 4
};

enum EMoveState {
    eNoDestRequested = 0,
    eMovingToDest = 1,
    eStoppingAtDest = 2,
    eFreeMove = 3
};

class PathFinderIF;

class PathMover : public BaseMover {
public:
    PathMover();
    virtual ~PathMover() {}
    virtual void LoadSave(ISerializerStream &stream, const bool bSaving);
    virtual void InitPos(const V3 &vCurPos);
    virtual void SetSpline(ZSHAPE *pSpline);
    virtual void FrameUpdate();
    virtual void MoveTo(const V3 &vPos, bool bStopAtDest);
    virtual void SetMoveParams(float fDefaultSpd, float fDefaultTurnSpd, float fDefaultAcc, float fDefaultDecc);
    virtual void Stop(float fStopDist);
    virtual const V3 &Pos() const;
    virtual const V3 &Dir() const;
    virtual const float Spd() const;
    virtual const float Acc() const;
    virtual const float DirFactor() const;
    virtual PathFinderIF *PathFinder() const;
    virtual void PathFinder(PathFinderIF *pPathFinder);
    void TempStop(float fStopDist);
    void Continue_();
    void SetTargetSpeedMultiplier(float fTargetSpdMultiplier, float fAccMultiplier);

private:
    void UpdateDistToDest();
    void CheckForStop();
    void UpdateSpeed();
    void UpdatePosition();
    void UpdateTurnState();
    const bool TurnAhead() const;
    void SetTargetSpeed(float fTargetSpd, float fAcc);
    const float CalcDistance(float fPosAcc, float fEndSpd) const;
    const float CalcAcceleration(float fDist, float fEndSpd) const;

    friend struct PathMoverLayoutCheck;
    PathFinderIF *m_pPathFinder;        // 0x324
    float m_fSpd;                       // 0x328
    float m_fAcc;                       // 0x32c
    float m_fTargetSpd;                 // 0x330
    float m_fDistToDest;                // 0x334
    bool m_bReachedDest;                // 0x338
    unsigned char unknown_339[0x33c - 0x339]; // 0x339
    EMoveState m_eMoveState;            // 0x33c
    ETurnState m_eTurnState;            // 0x340
    bool m_bStopAtDest;                 // 0x344
    bool m_bTempStop;                   // 0x345
    unsigned char unknown_346[0x348 - 0x346]; // 0x346
    float m_fTempStopStartTime;         // 0x348
    float m_fDefaultSpd;                // 0x34c
    float m_fDefaultTurnSpd;            // 0x350
    float m_fDefaultAcc;                // 0x354
    float m_fDefaultDecc;               // 0x358
    ZMSG m_msgPathFinished;             // 0x35c
};

typedef char check_pathmover_size[(sizeof(void *) != 4 || (sizeof(PathMover) == 0x360)) ? 1 : -1];
typedef char check_pathmover_align[(sizeof(void *) != 4 || (__alignof__(PathMover) == 4)) ? 1 : -1];

typedef void (PathMover::*PathMoverStopMethod)(float);

typedef void (PathMover::*PathMoverTempStopMethod)(float);

typedef void (PathMover::*PathMoverContinueMethod)();

#define OPENBLOOD_MEMBER_OFFSET(type, member) ((unsigned int)&(((type *)0)->member))
struct PathMoverLayoutCheck {
    OBM_LAYOUT_CHECK(check_pathfinder_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_pPathFinder) == 0x324));
    OBM_LAYOUT_CHECK(check_spd_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fSpd) == 0x328));
    OBM_LAYOUT_CHECK(check_acc_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fAcc) == 0x32c));
    OBM_LAYOUT_CHECK(check_targetspd_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fTargetSpd) == 0x330));
    OBM_LAYOUT_CHECK(check_disttodest_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fDistToDest) == 0x334));
    OBM_LAYOUT_CHECK(check_reacheddest_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_bReachedDest) == 0x338));
    OBM_LAYOUT_CHECK(check_movestate_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_eMoveState) == 0x33c));
    OBM_LAYOUT_CHECK(check_turnstate_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_eTurnState) == 0x340));
    OBM_LAYOUT_CHECK(check_stopatdest_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_bStopAtDest) == 0x344));
    OBM_LAYOUT_CHECK(check_tempstop_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_bTempStop) == 0x345));
    OBM_LAYOUT_CHECK(check_tempstopstarttime_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fTempStopStartTime) == 0x348));
    OBM_LAYOUT_CHECK(check_defaultspd_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fDefaultSpd) == 0x34c));
    OBM_LAYOUT_CHECK(check_defaultturnspd_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fDefaultTurnSpd) == 0x350));
    OBM_LAYOUT_CHECK(check_defaultacc_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fDefaultAcc) == 0x354));
    OBM_LAYOUT_CHECK(check_defaultdecc_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_fDefaultDecc) == 0x358));
    OBM_LAYOUT_CHECK(check_pathfinished_offset, (OPENBLOOD_MEMBER_OFFSET(PathMover, m_msgPathFinished) == 0x35c));
};
#undef OPENBLOOD_MEMBER_OFFSET

#endif
