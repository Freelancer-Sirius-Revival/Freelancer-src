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
#include "X86Math/X86Math.h"

#include <math.h>

#include <variant>

namespace
{
    // Added to the depth of the page.
    const float MASTER_WIN_DEPTH_BIAS = -1e-08f;
} // namespace

bool g_UIPageLayoutFrames = false;

void UIPageDrawLayoutFrame(const Transform* model, float x0, float y0, float x1, float y1)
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

void UIWidgetProjectExtent(const Matrix* mat, float z, float width, float height,
                           float* outWidth, float* outHeight)
{
    const Matrix& m = *mat;

    Vector source;

    source = {width, 0.0f, z};
    const Vector widthPoint = RotateVector(m, source);
    source = {0.0f, 0.0f, z};
    Vector origin = RotateVector(m, source);
    *outWidth = fabsf(widthPoint.x - origin.x);

    source = {0.0f, height, z};
    const Vector heightPoint = RotateVector(m, source);
    source = {0.0f, 0.0f, z};
    origin = RotateVector(m, source);
    *outHeight = fabsf(heightPoint.y - origin.y);
}

namespace UIPage
{
    // Retail: 0x00591510
    CPage::~CPage()
    {
        for (auto& [name, widget] : m_Widgets)
        {
            delete widget;
        }
        m_Widgets.clear();
    }

    // Retail: 0x005919f0
    CWin3D* CPage::FindWidget(const char* name) const
    {
        const auto it = m_Widgets.find(name);
        return it != m_Widgets.end() ? it->second : nullptr;
    }

    // Retail: 0x005916b0
    bool CPage::Instantiate(UIPageData& data, CWin3D* parent, const Transform& mat)
    {
        for (UIWidgetEntry& entry : data.Entries)
        {
            void* const payload =
                std::visit([](auto& value) -> void* { return &value; }, entry.Payload);
            CWin3D* const widget = WinFactoryCreate(entry.InstanceName.c_str(),
                                                    entry.TypeName.c_str(), parent, payload);
            if (widget == nullptr)
                return false;

            Transform local;
            MatrixSetIdentity(local.rotation);
            local.translation = {entry.Left, entry.Top, 0.0f};
            const Transform placed = MultiplyTransforms(mat, local);
            widget->SetTransform(&placed);

            // The earlier widget of the same name is not deleted with the page.
            m_Widgets[entry.InstanceName] = widget;
        }
        return true;
    }

    // Retail: 0x00594590
    std::unique_ptr<CPage> CreatePage(UIPageData& data, const Transform& mat, CWin3D* parent)
    {
        std::unique_ptr<CPage> newPage = std::make_unique<CPage>();
        if (!newPage->Instantiate(data, parent, mat))
            return nullptr;
        return newPage;
    }

    // Retail: 0x00591ae0
    CMasterWin::CMasterWin(UIPageData* data)
        : CWin3D()
        , m_PageData(data)
    {
    }

    // Retail: 0x00591ba0
    CMasterWin::~CMasterWin()
    {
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
        CWin3D::Create(newParent, nullptr);

        if (m_PageData == nullptr)
            return false;

        ICamera* camera = AsCamera(Win3DGetCamera());
        Vector topLeft;
        camera->Unproject(&topLeft, 0.0f, 0.0f);
        Vector bottomRight;
        camera->Unproject(&bottomRight,
                          (float)(int)g_RenderSurfaceWidth,
                          (float)(int)g_RenderSurfaceHeight);

        const float height = topLeft.y - bottomRight.y;

        Transform frame;
        MatrixSetIdentity(frame.rotation);
        frame.rotation.e[0][0] = height;
        frame.rotation.e[1][1] = height;
        frame.translation = {0.0f, 0.0f, MASTER_WIN_DEPTH_BIAS + topLeft.z};

        m_PageObject = CreatePage(*m_PageData, frame, this);
        return m_PageObject != nullptr;
    }

    // Retail: 0x00591de0
    void CMasterWin::Destroy()
    {
        m_PageObject.reset();
        HideAndDeactivate();
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
            child->Destroy();
        CWin3D::Unregister(this);
    }

    // Retail: 0x00591cb0
    CWin3D* CMasterWin::FindWidget(const char* name) const
    {
        if (m_PageObject == nullptr)
            return nullptr;
        CWin3D* const widget = m_PageObject->FindWidget(name);
        if (widget == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s has no widget %s, which the page needs\n",
                    __FILE__, __LINE__, m_PageData->File.c_str(), name);
        }
        return widget;
    }
}
