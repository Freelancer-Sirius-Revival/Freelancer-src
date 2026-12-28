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
void UIWidgetProjectExtent(Matrix const* mat, float z, float width, float height,
                           float* outWidth, float* outHeight);

// The widgets draw a red frame around their area ([Developer] menu_layout_frames of
// freelancer.ini).
extern bool g_UIPageLayoutFrames;

// A red rectangle in the coordinates of model.
void UIPageDrawLayoutFrame(Transform const* model, float x0, float y0, float x1, float y1);

namespace UIPage
{
    // Access to the widgets of a page.
    class IUIPage
    {
    public:
        virtual ~IUIPage() {}
        virtual unsigned GetCount() const = 0;
        // In the order of the names. Null when index is too large.
        virtual char const* GetWidgetName(unsigned index) const = 0;
        // As GetWidgetName.
        virtual CWin3D* GetWidget(unsigned index) const = 0;
        // Null when there is none.
        virtual CWin3D* FindWidget(char const* name) = 0;

        // The page file must give the widget the class T.
        template <class T>
        T* FindWidgetAs(char const* name)
        {
            return static_cast<T*>(FindWidget(name));
        }
    };

    // Owns the widgets of a page.
    class CPage : public IUIPage  // retail: Page
    {
    public:
        CPage();
        ~CPage() override;

        unsigned GetCount() const override;
        char const* GetWidgetName(unsigned index) const override;
        CWin3D* GetWidget(unsigned index) const override;
        CWin3D* FindWidget(char const* name) override;

        // Creates the widgets and places them with mat. False for an unknown widget type; the
        // widgets before it stay.
        bool Instantiate(UIWidgetEntry** entries, CWin3D* parent, Transform const* mat);

    private:
        std::map<std::string, CWin3D*> m_Widgets;

        CPage(CPage const&) = delete;
        CPage& operator=(CPage const&) = delete;
    };

    // Null for an unknown widget type.
    std::unique_ptr<CPage> CreatePage(UIPageData const* data, Transform const* mat, CWin3D* parent);

    // Base of the pages of the main menu.
    class CMasterWin : public CWin3D, public IUIPage, public CEventHandler  // retail: MasterWin
    {
    public:
        // data must outlive the window.
        explicit CMasterWin(UIPageData* data);
        ~CMasterWin() override;

        bool Create(CWin3D* newParent, void* payload) override;
        void Destroy() override;

        // Without a created page they return 0 or null.
        unsigned GetCount() const override;
        char const* GetWidgetName(unsigned index) const override;
        CWin3D* GetWidget(unsigned index) const override;
        CWin3D* FindWidget(char const* name) override;

        bool OnEvent(unsigned msgID) override;

    protected:
        UIPageData* m_PageData;
        std::unique_ptr<CPage> m_PageObject;

    private:
        CMasterWin(CMasterWin const&) = delete;
        CMasterWin& operator=(CMasterWin const&) = delete;
    };
}
