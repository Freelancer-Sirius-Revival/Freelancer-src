// A picture from a file, drawn over the whole screen: startup picture, loading screen and logo of
// the menu.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#pragma once

struct IBigImage2;

struct IImage
{
    virtual ~IImage();
    virtual bool Load(char const* path) = 0;
    virtual void Draw() = 0;
};

struct CUIImage : public IImage  // retail: Image
{
    CUIImage();
    ~CUIImage() override;

    // Files with another extension than "bmp" are read as TGA.
    bool Load(char const* path) override;
    // As high as the screen, in 4:3.
    void Draw() override;

    void Release();
    // Relative to the data path and TGAPath of the intro settings.
    bool LoadBmp(char const* path);
    // Relative to TGAPath. Only images with 32 bits per pixel.
    bool LoadTGA(char const* path);

private:
    IBigImage2* m_BigImage;

    CUIImage(CUIImage const&) = delete;
    CUIImage& operator=(CUIImage const&) = delete;
};

// Null when there is no memory.
CUIImage* CreateImage();

// Place of the picture on a screen wider than 4:3: -1 left, 0 centre (default), 1 right. The
// original stretches it.
void ImageSetWidescreenAlign(int side);
