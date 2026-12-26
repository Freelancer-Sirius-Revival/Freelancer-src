// The windows of a page file: CPage creates them, CMasterWin is the window around them.
//
// Retail: freelancer.exe, Client\Interface UIPage.

#pragma once

#include "Interface/EventHandler.h"
#include "UIPageDesc.h"
#include "Interface/WinControl.h"

#include "X86Math/X86Math.h"

#include <map>
#include <memory>
#include <string>

// Size of a widget after the rotation mat. z is the depth of the widget.
void UIWidgetProjectExtent(const Matrix* mat, float z, float width, float height,
                           float* outWidth, float* outHeight);

// The widgets draw a red frame around their area ([Developer] menu_layout_frames of
// freelancer.ini).
extern bool g_UIPageLayoutFrames;

// A red rectangle in the coordinates of model.
void UIPageDrawLayoutFrame(const Transform* model, float x0, float y0, float x1, float y1);

namespace UIPage
{
    // Owns the widgets of a page.
    class CPage  // retail: Page
    {
    public:
        CPage() = default;
        ~CPage();

        // Null when there is none.
        CWin3D* FindWidget(const char* name) const;

        // Creates the widgets and places them with mat. False for an unknown widget type; the
        // widgets before it stay.
        bool Instantiate(UIPageData& data, CWin3D* parent, const Transform& mat);

    private:
        std::map<std::string, CWin3D*> m_Widgets;

        CPage(const CPage&) = delete;
        CPage& operator=(const CPage&) = delete;
    };

    // Null for an unknown widget type.
    std::unique_ptr<CPage> CreatePage(UIPageData& data, const Transform& mat, CWin3D* parent);

    // Base of the pages of the main menu.
    class CMasterWin : public CWin3D, public CEventHandler  // retail: MasterWin
    {
    public:
        // data must outlive the window.
        explicit CMasterWin(UIPageData* data);
        ~CMasterWin() override;

        bool Create(CWin3D* newParent, void* payload) override;
        void Destroy() override;

        // Null without a created page. A missing widget is logged.
        CWin3D* FindWidget(const char* name) const;

        // The page file must give the widget the class T.
        template <class T>
        T* FindWidgetAs(const char* name) const
        {
            return static_cast<T*>(FindWidget(name));
        }

        bool OnEvent(unsigned msgID) override;

    protected:
        UIPageData* m_PageData;
        std::unique_ptr<CPage> m_PageObject;

    private:
        CMasterWin(const CMasterWin&) = delete;
        CMasterWin& operator=(const CMasterWin&) = delete;
    };
}
