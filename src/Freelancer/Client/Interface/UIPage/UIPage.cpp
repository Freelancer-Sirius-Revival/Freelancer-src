// CPage and CMasterWin.
//
// Retail: freelancer.exe, Client\Interface UIPage.

#include "UIPage.h"

#include "Core/RenderMgr.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "DACOM/DACOM.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>
#include <utility>

namespace
{
    // -1e-08f, added to the depth of the page.
    unsigned const MASTER_WIN_DEPTH_BIAS_BITS = 0xb22bcc77;
} // namespace

bool g_UIPageLayoutFrames = false;

void UIPageDrawLayoutFrame(Transform const* model, float x0, float y0, float x1, float y1)
{
    Win3DBindModelview(AsCamera(Win3DGetCamera()), model);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_BLEND);
    Win3DColor3Ub(0xff, 0, 0);
    Win3DBegin(WIN3D_LINE_LOOP);
    Win3DVertex3f(x0, y0, 0.0f);
    Win3DVertex3f(x1, y0, 0.0f);
    Win3DVertex3f(x1, y1, 0.0f);
    Win3DVertex3f(x0, y1, 0.0f);
    Win3DEnd();
}

void UIWidgetProjectExtent(Matrix const* mat, float z, float width, float height,
                           float* outWidth, float* outHeight)
{
    Matrix const& m = *mat;

    Vector source;

    source = {width, 0.0f, z};
    Vector const widthPoint = RotateVector(m, source);
    source = {0.0f, 0.0f, z};
    Vector origin = RotateVector(m, source);
    *outWidth = fabsf(widthPoint.x - origin.x);

    source = {0.0f, height, z};
    Vector const heightPoint = RotateVector(m, source);
    source = {0.0f, 0.0f, z};
    origin = RotateVector(m, source);
    *outHeight = fabsf(heightPoint.y - origin.y);
}

namespace UIPage
{
    CPage::CPage()
    {
    }

    // Retail: 0x00591510
    CPage::~CPage()
    {
        for (auto& [name, widget] : m_Widgets)
        {
            delete widget;
        }
        m_Widgets.clear();
    }

    // Retail: 0x00415070
    unsigned CPage::GetCount()
    {
        return (unsigned)m_Widgets.size();
    }

    // Retail: 0x00591900
    char const* CPage::GetWidgetName(unsigned index)
    {
        std::map<std::string, CWin3D*>::iterator it = m_Widgets.begin();
        while (it != m_Widgets.end())
        {
            unsigned const remaining = index;
            --index;
            if (remaining == 0)
                break;
            ++it;
        }
        if (it == m_Widgets.end())
            return nullptr;
        return it->first.c_str();
    }

    // Retail: 0x00591980
    CWin3D* CPage::GetWidget(unsigned index)
    {
        std::map<std::string, CWin3D*>::iterator it = m_Widgets.begin();
        while (it != m_Widgets.end())
        {
            unsigned const remaining = index;
            --index;
            if (remaining == 0)
                break;
            ++it;
        }
        if (it == m_Widgets.end())
            return nullptr;
        return it->second;
    }

    // Retail: 0x005919f0
    CWin3D* CPage::FindWidget(char const* name)
    {
        std::map<std::string, CWin3D*>::iterator it = m_Widgets.find(std::string(name));
        if (it == m_Widgets.end())
            return nullptr;
        return it->second;
    }

    // Nested widgets are children of widget, but their positions are relative to the page.
    // Retail: 0x005916b0
    bool CPage::Instantiate(UIWidgetEntry** entries, CWin3D* parent,
                           Transform const* mat)
    {
        bool result = true;
        if (entries == nullptr || *entries == nullptr)
            return result;

        for (UIWidgetEntry** cursor = entries; *cursor != nullptr; ++cursor)
        {
            UIWidgetEntry* entry = *cursor;

            CWin3D* widget =
                WinFactoryCreate(entry->InstanceName, entry->TypeName, parent, entry->Payload);
            if (widget == nullptr)
                return false;

            Transform local;
            MatrixSetIdentity(local.rotation);
            local.translation = {entry->Left, entry->Top, 0.0f};


            Transform placed = MultiplyTransforms(*mat, local);
            widget->SetTransform(&placed);

            // The earlier widget of the same name is not deleted with the page.
            m_Widgets[std::string(entry->InstanceName)] = widget;

            result = Instantiate(entry->NestedChildren, widget, mat);
        }
        return result;
    }

    // Retail: 0x00594590
    CPage* CreatePage(UIPageData* data, Transform const* mat, CWin3D* parent)
    {
        CPage* newPage = new CPage();
        if (!newPage->Instantiate(data->Entries, parent, mat))
        {
            delete newPage;
            return nullptr;
        }
        return newPage;
    }

    // Retail: 0x00591ae0
    CMasterWin::CMasterWin(UIPageData* data)
        : CWin3D()
        , m_PageData(data)
        , m_PageObject(nullptr)
    {
    }

    // Retail: 0x00591ba0
    CMasterWin::~CMasterWin()
    {
        if (m_PageObject != nullptr)
        {
            delete m_PageObject;
            m_PageObject = nullptr;
        }
    }

    // Retail: 0x0053f330
    bool CMasterWin::OnEvent(unsigned /*msgID*/)
    {
        return false;
    }

    // Without page data it returns false, but the window is registered and visible. The unit of a
    // page file is the height of the screen.
    // Retail: 0x00591cd0
    bool CMasterWin::Create(CWin3D* newParent, void* /*payload*/)
    {
        CWin3D::Reparent(this, newParent);
        Win3DRegister(this);
        Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

        if (m_PageData == nullptr)
            return false;

        ICamera* camera = AsCamera(Win3DGetCamera());
        Vector topLeft;
        camera->Unproject(&topLeft, 0.0f, 0.0f);
        Vector bottomRight;
        camera->Unproject(&bottomRight,
                          (float)(int)g_RenderSurfaceWidth,
                          (float)(int)g_RenderSurfaceHeight);

        float const height = topLeft.y - bottomRight.y;

        Transform frame;
        frame.rotation.e[0][0] = height;
        frame.rotation.e[0][1] = 0.0f;
        frame.rotation.e[0][2] = 0.0f;
        frame.rotation.e[1][0] = 0.0f;
        frame.rotation.e[1][1] = height;
        frame.rotation.e[1][2] = 0.0f;
        frame.rotation.e[2][0] = 0.0f;
        frame.rotation.e[2][1] = 0.0f;
        frame.rotation.e[2][2] = 1.0f;
        frame.translation.x = 0.0f;
        frame.translation.y = 0.0f;
        frame.translation.z = BitCast<float>(MASTER_WIN_DEPTH_BIAS_BITS) + topLeft.z;

        m_PageObject = CreatePage(m_PageData, &frame, this);
        return m_PageObject != nullptr;
    }

    // Retail: 0x00591de0
    void CMasterWin::Destroy()
    {
        if (m_PageObject != nullptr)
        {
            delete m_PageObject;
            m_PageObject = nullptr;
        }
        HideAndDeactivate();
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
            child->Destroy();
        CWin3D::Unregister(this);
    }

    // Retail: 0x00591c60
    unsigned CMasterWin::GetCount()
    {
        if (m_PageObject == nullptr)
            return 0;
        return m_PageObject->GetCount();
    }

    // Retail: 0x00591c70
    char const* CMasterWin::GetWidgetName(unsigned index)
    {
        if (m_PageObject == nullptr)
            return nullptr;
        return m_PageObject->GetWidgetName(index);
    }

    // Retail: 0x00591c90
    CWin3D* CMasterWin::GetWidget(unsigned index)
    {
        if (m_PageObject == nullptr)
            return nullptr;
        return m_PageObject->GetWidget(index);
    }

    // Retail: 0x00591cb0
    CWin3D* CMasterWin::FindWidget(char const* name)
    {
        if (m_PageObject == nullptr)
            return nullptr;
        CWin3D* const widget = m_PageObject->FindWidget(name);
        if (widget == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s has no widget %s, which the page needs\n",
                    __FILE__, __LINE__, m_PageData->File, name);
        }
        return widget;
    }
}
