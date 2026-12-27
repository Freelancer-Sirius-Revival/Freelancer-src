// The list of the HUD elements, their base class, their factories and the steering arrows of
// mouse flight.
//
// Retail: freelancer.exe, Client\space\HUD.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Common/Watchable.h"
#include "Common/FixedString.h"
#include "Interface/EventHandler.h"

class INIReader;
struct IObjRW;
struct CSpaceCamera;
struct SpaceCommand;
struct TextureRef;
class CNNTextControl;

// Meters. The radar range of a ship without a scanner ([Hud] default_radar_range). A scanner with
// a shorter range limits the contact list, the cursor and the tool tip; a longer range has no
// limit. Defined in HUD_ContactList.cpp.
extern float g_DefaultRadarRange;

// Moves the name of a player down by [Hud] player_name_drop. Defined in HUD_ContactList.cpp.
void HUDLowerPlayerName(CNNTextControl* name);

// An element of the HUD. SetViewport gets the view rectangle of the HUD camera. An element whose
// Init returns false is deleted. Shutdown is called before all elements are deleted.
// FilterCommand and HandleCommand return true for a command that needs no more work.

class CHUDItem
{
public:
    CHUDItem();
    virtual ~CHUDItem();

    virtual void SetViewport(int const* viewRect4);
    virtual bool Init();
    virtual void Shutdown();
    virtual void SetTarget(IObjRW* target);
    virtual void Render(CSpaceCamera* camera, float deltaSeconds);
    virtual bool FilterCommand(SpaceCommand* command);
    virtual bool HandleCommand(SpaceCommand* command);

    // Shows the string m_ToolTipIDs in the tool tip window. Call it in each frame while the mouse
    // is over the element.
    void ShowToolTip();


protected:
    BaseWatcher m_Target;
    int m_ToolTipIDs;            // tool_tip_id

public:
    CHUDItem* Next;             // next element in the list

private:
    CHUDItem(CHUDItem const&) = delete;
    CHUDItem& operator=(CHUDItem const&) = delete;
};

// Makes the element of one section of hud.ini. The constructor puts the factory into the list,
// the destructor takes it out.

class CHUDItemFactory
{
public:
    explicit CHUDItemFactory(char const* sectionName);
    ~CHUDItemFactory();

    virtual CHUDItem* Create(INIReader& reader);

    CHUDItemFactory* GetNext() const { return m_Next; }
    FixedString<32> const& GetSectionName() const { return m_SectionName; }

private:
    void AddToFactoryList();
    void RemoveFromFactoryList();

    CHUDItemFactory* m_Next;
    FixedString<32> m_SectionName;

private:
    CHUDItemFactory(CHUDItemFactory const&) = delete;
    CHUDItemFactory& operator=(CHUDItemFactory const&) = delete;
};

// Returns the CHUDItem of the new T. That is not the address of T when CHUDItem is not its first
// base (CHUD_Receiver).
template <class T>
class CHudfactory : public CHUDItemFactory
{
public:
    explicit CHudfactory(char const* sectionName) : CHUDItemFactory(sectionName) {}

    CHUDItem* Create(INIReader& reader) override
    {
        T* const element = new T(reader);
        return element;
    }
};

struct CHUD_Steer : public CHUDItem
{
    explicit CHUD_Steer(INIReader& reader);
    ~CHUD_Steer() override;

    void Render(CSpaceCamera* camera, float deltaSeconds) override;

private:
    float m_Radius;                  // radius: size of the dead zone in the units of range
    float m_Range;                   // range: distance of the cursor from the centre at full steering
    CClientMeshHolder m_MeshHolder;
};

class CHUD_SteerFactory : public CHUDItemFactory
{
public:
    explicit CHUD_SteerFactory(char const* sectionName) : CHUDItemFactory(sectionName) {}
    CHUDItem* Create(INIReader& reader) override;
};

void HUDElementFactoryListInit();

void HUDElementListInit();
void HUDElementListSetTarget(IObjRW* target);
void HUDElementListSetViewport(int const* viewRect4);
// Draws the elements in the order of hud.ini.
void HUDElementListRender(CSpaceCamera* camera, float deltaSeconds);
// True when an element has used up the command.
bool HUDElementListFilterCommand(SpaceCommand* command);
bool HUDElementListHandleCommand(SpaceCommand* command);
// Deletes all elements and the shapes of the HUD.
void HUDElementListShutdown();

// The path of hud.ini, at most 259 characters.
void SetHUDINIPath(char const* path);

// Reads hud.ini: [HUD] with shapes, static_txm and static_blend, and one element for each other
// section.
void LoadHUDElementsFromINI();

// Blend factors of the noise in the comm window, source first ([HUD] static_blend). Other values
// draw no noise.
enum HUDStaticBlend : int
{
    HUD_STATIC_BLEND_SRCALPHA_INVSRCALPHA = 1,
    HUD_STATIC_BLEND_SRCALPHA_ONE = 2,
    HUD_STATIC_BLEND_SRCCOLOR_INVSRCALPHA = 3,
    HUD_STATIC_BLEND_SRCCOLOR_ONE = 4,
    HUD_STATIC_BLEND_ONE_INVSRCALPHA = 5,
    HUD_STATIC_BLEND_ONE_ONE = 6,       // at half brightness
    HUD_STATIC_BLEND_OPAQUE = 7,        // no blending
};

TextureRef* GetHUDStaticTexture();
HUDStaticBlend GetHUDStaticBlend();

void HUDVec3ScaleByInverse(Vector* out, Vector const* in, float length);

// Rotation about Y in a row-major matrix, radians.
void HUDMatrixRotationY(Matrix* m, float angle);
// Rotates m about X, radians.
void HUDMatrixRotateRows12(Matrix* m, float angle);
void HUDMatrixRotateRows01(Matrix* m, float angle);

// Radians from positive Y towards negative X. The zero vector gives 0.
float HUDVectorAngle(float x, float y);
