// IImage and CUIImage: a full-screen picture held in an ximage.dll BigImage.
//
// Three users: the startup screen InitializeEngine shows (a stack local), the loading screen,
// and the menu logo of CIntroFocus.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#pragma once

struct IBigImage2;

// A picture that loads from a file and draws over the screen.
struct IImage
{
    virtual ~IImage();
    virtual bool Load(char const* path) = 0;
    virtual void Draw() = 0;
};

// A BMP or TGA picture held in a BigImage.
struct CUIImage : public IImage  // retail: Image
{
    CUIImage();
    ~CUIImage() override;

    // By the extension after the last '.', "bmp" (DACOM stricmp) goes to
    // LoadBmp; everything else, including no extension, to LoadTGA.
    bool Load(char const* path) override;
    // Draw at full height with the current widescreen alignment.
    void Draw() override;

    // Release the BigImage and clear m_BigImage.
    void Release();
    // LoadImageA the DIB <data path>[\]<tgaPath><path> into a BigImage.
    bool LoadBmp(char const* path);
    // Map the TGA through a "FileSystem" rooted at tgaPath and build a
    // BigImage from the mapped pixels (32-bit formats only).
    bool LoadTGA(char const* path);

private:
    // The original has 16 bytes here that nothing writes or reads.
    IBigImage2* m_BigImage;

    CUIImage(CUIImage const&) = delete;
    CUIImage& operator=(CUIImage const&) = delete;
};

// Allocates a CUIImage; null when the allocation fails.
CUIImage* CreateImage();

// Where CUIImage::Draw puts its 4:3 picture on a wider surface until told otherwise (the
// original always stretches it): -1 against the left edge, +1 against the right, 0 centred
// (the default).
void ImageSetWidescreenAlign(int side);
