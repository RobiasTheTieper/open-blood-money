#ifndef OPENBLOOD_INCLUDE_ENGINE_ZWINDOWS_XMLINTERFACE_SYSTEM_MENUELEMENTS_H
#define OPENBLOOD_INCLUDE_ENGINE_ZWINDOWS_XMLINTERFACE_SYSTEM_MENUELEMENTS_H

#include "openblood/layout.h"

#include "openblood/engine_types.h"

struct ZXMLGUISystem;
struct IMenuFactoryInterface;
struct ZGUIBase;
struct IGUIElement;
struct IWindowInterface;
struct IOptionsInterface;
struct ZColorSet;
class ZListDataInterface;
class ITableDataInterface;
struct ZButtonGraphic;

struct ZMenuElementsLayoutCheck;

class ZMenuElements {
    friend struct ZMenuElementsLayoutCheck;
    friend class ZSaveGameTextBlock;
    friend class ZShowVar;
    friend class ZNewButton;
    friend class ZDefaultButton;
    friend class ZXMLGUISystem;
    friend class ZGUITable;
    friend class ZGUIList;
    friend class ZHM3HintDetail;

public:
    ZXMLGUISystem *GetXMLGUISystem() const { return m_pXMLGUISystem; }
    ZMenuElements();
    virtual ~ZMenuElements();
    virtual void Init();
    virtual void ReadXML() = 0;
    virtual void WindowClosed(const char *pszWindowName);
    virtual IOptionsInterface *GetOptionsInterface();
    virtual int GetActivatedBy(int iId);
    enum EGUIBaseType {
        EGUI_ELEMENT = 0,
        EWINDOW = 1,
        ECOLOR_SET = 2,
        EBUTTON_GRAPHIC = 3,
        EMISC = 4
    };

    // One registry slot: the stored GUI base and the kind of element it is.
    struct SGUIBaseType {
        ZGUIBase *pGUIBase; // 0x0
        EGUIBaseType eType; // 0x4
    };

    ZGUIBase *Create(const char *pszTag, const char *pszType);
    IGUIElement *GetGUIElement(const char *pszName);
    IGUIElement *GetGUIElement(int32 iIndex);
    void AddFactory(IMenuFactoryInterface *pMenuFactory);
    void ReadFiles(const char **apszFiles);
    int32 AddGUIBase(ZGUIBase *pGUIBase, EGUIBaseType eType);
    ZColorSet *CreateColorSet();
    ZButtonGraphic *CreateButtonGraphic();
    IWindowInterface *GetWindow(const char *pszName);
    ZColorSet *GetColorSet(const char *pszName);
    ZButtonGraphic *GetButtonGraphic(const char *pszName);
    ZXMLGUISystem *GetGUISystem() const { return m_pXMLGUISystem; }

protected:
    void DeleteMenuElements();
    IGUIElement *CreateGUIElement(const char *pszType);
    IWindowInterface *CreateGUIWindow(const char *pszType);
    ZGUIBase *CreateMisc(const char *pszTag);
    ZListDataInterface *GetListDataInterface(const char *pszName);
    ITableDataInterface *GetTableDataInterface(const char *pszName);
    ZGUIBase *GetGUIBase(const char *pszName, EGUIBaseType eType);

private:
    ZXMLGUISystem *m_pXMLGUISystem;             // 0x0004
    SGUIBaseType m_aGUIBaseType[1024];          // 0x0008
    int32 m_iNumOfGUIBaseType;                  // 0x2008
    IMenuFactoryInterface *m_apMenuFactory[4];  // 0x200c
    int32 m_iNumOfMenuFactories;                // 0x201c
    IMenuFactoryInterface *m_pStandardFactory;  // 0x2020
};

// The debug records name the registry slot at namespace scope; keep that name
// available as an alias of the nested type.
typedef ZMenuElements::SGUIBaseType SGUIBaseType;

#define OPENBLOOD_ZMENUELEMENTS_OFFSET(member) \
    ((unsigned int)&(((ZMenuElements *)0)->member))

OBM_LAYOUT_CHECK(check_zmenuelements_size, (sizeof(ZMenuElements) == 0x2024));
OBM_LAYOUT_CHECK(check_zmenuelements_align, (__alignof__(ZMenuElements) == 4));
OBM_LAYOUT_CHECK(check_zmenuelements_sguibasetype_size, (sizeof(SGUIBaseType) == 0x8));
OBM_LAYOUT_CHECK(check_zmenuelements_sguibasetype_align, (__alignof__(SGUIBaseType) == 4));
OBM_LAYOUT_CHECK(check_zmenuelements_sguibasebase_offset, ((unsigned int)&((SGUIBaseType *)0)->pGUIBase == 0x0));
OBM_LAYOUT_CHECK(check_zmenuelements_sguibasetype_offset, ((unsigned int)&((SGUIBaseType *)0)->eType == 0x4));

// GetGUIBase is protected, so its interface check is expressed through a
// derived type that can name the member.
struct ZMenuElementsInterfaceCheck : ZMenuElements {
    typedef ZGUIBase *(ZMenuElements::*GetGUIBaseMethod)(
        const char *, EGUIBaseType);
};

// Offset and layout checks for the private registry members.
struct ZMenuElementsLayoutCheck {
    OBM_LAYOUT_CHECK(check_zmenuelements_xmlguisystem_offset, (OPENBLOOD_ZMENUELEMENTS_OFFSET(m_pXMLGUISystem) == 0x4));
    OBM_LAYOUT_CHECK(check_zmenuelements_guibasearray_offset, (OPENBLOOD_ZMENUELEMENTS_OFFSET(m_aGUIBaseType) == 0x8));
    OBM_LAYOUT_CHECK(check_zmenuelements_numguibase_offset, (OPENBLOOD_ZMENUELEMENTS_OFFSET(m_iNumOfGUIBaseType) == 0x2008));
    OBM_LAYOUT_CHECK(check_zmenuelements_factoryarray_offset, (OPENBLOOD_ZMENUELEMENTS_OFFSET(m_apMenuFactory) == 0x200c));
    OBM_LAYOUT_CHECK(check_zmenuelements_numfactories_offset, (OPENBLOOD_ZMENUELEMENTS_OFFSET(m_iNumOfMenuFactories) == 0x201c));
    OBM_LAYOUT_CHECK(check_zmenuelements_standardfactory_offset, (OPENBLOOD_ZMENUELEMENTS_OFFSET(m_pStandardFactory) == 0x2020));
};

#undef OPENBLOOD_ZMENUELEMENTS_OFFSET

#endif
