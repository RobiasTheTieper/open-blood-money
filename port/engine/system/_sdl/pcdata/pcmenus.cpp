#include "engine/system/_sdl/pcdata/pcmenus.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The PC frontend.xml comments out the PS2's default colour set and adds a
// DisableColor; the disc's line is put back.
static const char s_szPcDefaultColorSet[] =
    "<!-- ColorSetDefinition Name=\"Default\" NormalColor=\"0xffececec\" FocusColor=\"0xffffffff\" DisableColor=\"0xffffffff\" /-->";
static const char s_szPs2DefaultColorSet[] = "<ColorSetDefinition Name=\"Default\" NormalColor=\"0xffececec\" FocusColor=\"0xffffffff\" />";

static const char s_szEax[] = "Option=\"UseEAX\"";

struct SBuilder {
    char *pData;
    size_t lSize;
    size_t lCapacity;
    bool bFailed;
};

static void Append(SBuilder *pOut, const char *pText, size_t lLength)
{
    if (pOut->bFailed)
        return;
    if (pOut->lSize + lLength > pOut->lCapacity) {
        size_t lCapacity = pOut->lCapacity * 2 + lLength;
        char *pData = static_cast<char *>(realloc(pOut->pData, lCapacity));
        if (!pData) {
            pOut->bFailed = true;
            return;
        }
        pOut->pData = pData;
        pOut->lCapacity = lCapacity;
    }
    memcpy(pOut->pData + pOut->lSize, pText, lLength);
    pOut->lSize += lLength;
}

static void AppendText(SBuilder *pOut, const char *pszText)
{
    Append(pOut, pszText, strlen(pszText));
}

static bool StartsWith(const char *p, const char *pEnd, const char *pszText)
{
    const size_t lLength = strlen(pszText);
    return static_cast<size_t>(pEnd - p) >= lLength && memcmp(p, pszText, lLength) == 0;
}

static const char *Find(const char *p, const char *pEnd, const char *pszText)
{
    for (; p < pEnd; p++) {
        if (StartsWith(p, pEnd, pszText))
            return p;
    }
    return 0;
}

// The end of the tag starting at p (just past its '>'), or 0.
static const char *TagEnd(const char *p, const char *pEnd)
{
    bool bQuoted = false;
    for (; p < pEnd; p++) {
        if (*p == '"')
            bQuoted = !bQuoted;
        else if (*p == '>' && !bQuoted)
            return p + 1;
    }
    return 0;
}

// The end of the element whose start tag is [pTag, pTagEnd): the start tag
// itself when it closes itself, else just past the matching </GuiElement>.
static const char *ElementEnd(const char *pTag, const char *pTagEnd, const char *pEnd)
{
    if (pTagEnd - pTag >= 2 && pTagEnd[-2] == '/')
        return pTagEnd;
    int32 lDepth = 1;
    const char *p = pTagEnd;
    while (p < pEnd) {
        const char *pOpen = Find(p, pEnd, "<GuiElement");
        const char *pClose = Find(p, pEnd, "</GuiElement>");
        if (!pClose)
            return 0;
        if (pOpen && pOpen < pClose) {
            const char *pOpenEnd = TagEnd(pOpen, pEnd);
            if (!pOpenEnd)
                return 0;
            if (!(pOpenEnd[-2] == '/'))
                lDepth++;
            p = pOpenEnd;
            continue;
        }
        p = pClose + strlen("</GuiElement>");
        if (--lDepth == 0)
            return p;
    }
    return 0;
}

bool PcConvertMenuXml(const uint8 *pData, size_t lSize, uint8 **ppOut, size_t *plOut, SPcMenusReport *pReport)
{
    SPcMenusReport Report;
    memset(&Report, 0, sizeof(Report));
    *ppOut = 0;
    *plOut = 0;
    const char *p = reinterpret_cast<const char *>(pData);
    const char *pEnd = p + lSize;
    SBuilder Out = { 0, 0, 0, false };
    while (p < pEnd) {
        if (StartsWith(p, pEnd, s_szPcDefaultColorSet)) {
            AppendText(&Out, s_szPs2DefaultColorSet);
            p += strlen(s_szPcDefaultColorSet);
            Report.lRestored++;
            continue;
        }
        if (StartsWith(p, pEnd, "<!--")) {
            const char *pClose = Find(p + 4, pEnd, "-->");
            const char *pAfter = pClose ? pClose + 3 : pEnd;
            Append(&Out, p, pAfter - p);
            p = pAfter;
            continue;
        }
        if (StartsWith(p, pEnd, "<GuiElement")) {
            const char *pTagEnd = TagEnd(p, pEnd);
            if (pTagEnd && Find(p, pTagEnd, s_szEax)) {
                const char *pElementEnd = ElementEnd(p, pTagEnd, pEnd);
                if (pElementEnd) {
                    p = pElementEnd;
                    Report.lRemoved++;
                    continue;
                }
            }
        }
        Append(&Out, p, 1);
        p++;
    }
    if (Out.bFailed || !Out.pData) {
        free(Out.pData);
        return false;
    }
    *ppOut = reinterpret_cast<uint8 *>(Out.pData);
    *plOut = Out.lSize;
    if (pReport)
        *pReport = Report;
    return true;
}
