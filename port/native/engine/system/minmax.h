#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_MINMAX_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_MINMAX_H

inline float ZMin(float fVal, float fLimit)
{
    return fVal < fLimit ? fVal : fLimit;
}

inline float ZMax(float fVal, float fLimit)
{
    return fVal > fLimit ? fVal : fLimit;
}

#define ZMinTo(fDest, fVal, fLimit) ((fDest) = (fVal) < (fLimit) ? (fVal) : (fLimit))
#define ZMaxTo(fDest, fVal, fLimit) ((fDest) = (fVal) > (fLimit) ? (fVal) : (fLimit))

#endif
