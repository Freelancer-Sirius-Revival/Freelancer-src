// frame_dissect.cpp -- Single-frame draw-call dissection (frame_dissect).

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Single-frame draw-call dissection (frame_dissect)
// ---------------------------------------------------------------------------

namespace {

struct DissectResolvedSymbol {
    std::string module;
    std::string function;
    std::string file;
    int line = 0;
    bool hasFunction = false;
    bool hasLine = false;
};

constexpr int kDissectStageJpegQuality = 88;

std::vector<uint8_t> g_DissectCurrBgra;

std::vector<uint8_t> g_DissectThumbBgra;

std::vector<uint8_t> g_DissectBgrScratch;

std::vector<uint8_t> g_DissectMaskGray;

std::vector<uint8_t> g_DissectDiffBits;

std::vector<bool> g_DissectTmpSaved;

int g_DissectLastEventCountAtDraw = 0;

DissectStateShadow g_DissectPrevDrawState;

bool g_DissectHasPrevDrawState = false;

std::array<float, 16> g_DissectWorldMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::array<float, 16> g_DissectViewMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::array<float, 16> g_DissectProjMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::vector<std::array<float, 16>> g_DissectMatrices;

std::unordered_map<uintptr_t, DissectResolvedSymbol> g_DissectSymCache;

// Standard D3D8/9 render-state IDs seeded at BeginScene (matches RP9 RENDER_STATE_PROPERTIES).
constexpr unsigned int kTrackedRenderStateIds[] = {
    7,   8,   9,   10,  14,  15,  16,  19,  20,  22,  23,  24,  25,  26,  27,  28,
    29,  30,  34,  35,  36,  37,  38,  40,  47,  48,  52,  53,  54,  55,  56,  57,
    58,  59,  60,  128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 139, 140, 141,
    142, 143, 145, 146, 147, 148, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160,
    161, 162, 163, 164, 165, 166, 167, 168, 170, 171, 172, 173};

constexpr int kTrackedTssIds[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 13, 14,
                                  15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28};

std::string NormalizeSlashes(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return s;
}

std::string ExtractModuleRange(HMODULE mod, uintptr_t& outBase, uintptr_t& outEnd) {
    outBase = 0;
    outEnd = 0;
    if (!mod) return "";
    auto* base = reinterpret_cast<const uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return "";
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return "";
    outBase = reinterpret_cast<uintptr_t>(mod);
    outEnd = outBase + static_cast<uintptr_t>(nt->OptionalHeader.SizeOfImage);
    char path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    std::string full(path, len);
    const size_t slash = full.find_last_of("\\/");
    return (slash == std::string::npos) ? full : full.substr(slash + 1);
}

void RefreshIgnoredModuleRanges() {
    if (g_SelfBase == 0 && g_SelfModule) {
        ExtractModuleRange(g_SelfModule, g_SelfBase, g_SelfEnd);
    }
    if (g_Rp9Base == 0) {
        HMODULE rp9 = GetModuleHandleA("RP9.dll");
        if (rp9) {
            ExtractModuleRange(rp9, g_Rp9Base, g_Rp9End);
        }
    }
}

bool IsIgnoredStackAddr(uintptr_t addr) {
    RefreshIgnoredModuleRanges();
    if (g_SelfBase != 0 && addr >= g_SelfBase && addr < g_SelfEnd) return true;
    if (g_Rp9Base != 0 && addr >= g_Rp9Base && addr < g_Rp9End) return true;
    return false;
}

std::string NormalizeRepoSourcePath(const char* rawFile) {
    if (!rawFile || rawFile[0] == '\0') return "";
    const std::string norm = NormalizeSlashes(rawFile);
    const std::string low = ToLower(norm);
    static const char* const kKnownRoots[] = {
        "engine/", "freelancer/", "game/", "include/", "flserver/", "listserver/", "network/",
        "thirdparty/"};
    size_t searchPos = 0;
    while (searchPos < low.size()) {
        size_t pos = std::string::npos;
        if (searchPos == 0 && low.rfind("src/", 0) == 0) {
            pos = 0;
        } else {
            const size_t found = low.find("/src/", searchPos);
            if (found != std::string::npos) {
                pos = found + 1;
            }
        }
        if (pos == std::string::npos) break;
        const size_t afterSrc = pos + 4;
        for (const char* root : kKnownRoots) {
            const size_t rootLen = std::strlen(root);
            if (low.compare(afterSrc, rootLen, root) == 0) {
                return std::string("src/") + norm.substr(afterSrc);
            }
        }
        searchPos = afterSrc;
    }
    return "";
}

const char* PrimTypeName(unsigned long prim) {
    switch (prim) {
    case 1: return "POINTLIST";
    case 2: return "LINELIST";
    case 3: return "LINESTRIP";
    case 4: return "TRIANGLELIST";
    case 5: return "TRIANGLESTRIP";
    case 6: return "TRIANGLEFAN";
    default: return nullptr;
    }
}

const char* PixelFormatName(int pfId) {
    switch (pfId) {
    case 1: return "P8";
    case 2: return "R8G8B8";
    case 3: return "R5G6B5";
    case 4: return "X1R5G5B5";
    case 5: return "A4R4G4B4";
    case 6: return "A1R5G5B5";
    case 7: return "A8R8G8B8";
    case 8: return "X8R8G8B8";
    case 10: return "DXT1";
    case 11: return "DXT2";
    case 12: return "DXT3";
    case 13: return "DXT4";
    case 14: return "DXT5";
    default: return nullptr;
    }
}

const char* RenderStateName(unsigned int rs) {
    switch (rs) {
    case 7: return "ZENABLE";
    case 8: return "FILLMODE";
    case 9: return "SHADEMODE";
    case 10: return "LINEPATTERN";
    case 14: return "ZWRITEENABLE";
    case 15: return "ALPHATESTENABLE";
    case 16: return "LASTPIXEL";
    case 19: return "SRCBLEND";
    case 20: return "DESTBLEND";
    case 22: return "CULLMODE";
    case 23: return "ZFUNC";
    case 24: return "ALPHAREF";
    case 25: return "ALPHAFUNC";
    case 26: return "DITHERENABLE";
    case 27: return "ALPHABLENDENABLE";
    case 28: return "FOGENABLE";
    case 29: return "SPECULARENABLE";
    case 30: return "ZVISIBLE";
    case 34: return "FOGCOLOR";
    case 35: return "FOGTABLEMODE";
    case 36: return "FOGSTART";
    case 37: return "FOGEND";
    case 38: return "FOGDENSITY";
    case 40: return "EDGEANTIALIAS";
    case 47: return "ZBIAS";
    case 48: return "RANGEFOGENABLE";
    case 52: return "STENCILENABLE";
    case 53: return "STENCILFAIL";
    case 54: return "STENCILZFAIL";
    case 55: return "STENCILPASS";
    case 56: return "STENCILFUNC";
    case 57: return "STENCILREF";
    case 58: return "STENCILMASK";
    case 59: return "STENCILWRITEMASK";
    case 60: return "TEXTUREFACTOR";
    case 128: return "WRAP0";
    case 129: return "WRAP1";
    case 130: return "WRAP2";
    case 131: return "WRAP3";
    case 132: return "WRAP4";
    case 133: return "WRAP5";
    case 134: return "WRAP6";
    case 135: return "WRAP7";
    case 136: return "CLIPPING";
    case 137: return "LIGHTING";
    case 139: return "AMBIENT";
    case 140: return "FOGVERTEXMODE";
    case 141: return "COLORVERTEX";
    case 142: return "LOCALVIEWER";
    case 143: return "NORMALIZENORMALS";
    case 145: return "DIFFUSEMATERIALSOURCE";
    case 146: return "SPECULARMATERIALSOURCE";
    case 147: return "AMBIENTMATERIALSOURCE";
    case 148: return "EMISSIVEMATERIALSOURCE";
    case 151: return "VERTEXBLEND";
    case 152: return "CLIPPLANEENABLE";
    case 153: return "SOFTWAREVERTEXPROCESSING";
    case 154: return "POINTSIZE";
    case 155: return "POINTSIZE_MIN";
    case 156: return "POINTSPRITEENABLE";
    case 157: return "POINTSCALEENABLE";
    case 158: return "POINTSCALE_A";
    case 159: return "POINTSCALE_B";
    case 160: return "POINTSCALE_C";
    case 161: return "MULTISAMPLEANTIALIAS";
    case 162: return "MULTISAMPLEMASK";
    case 163: return "PATCHEDGESTYLE";
    case 164: return "PATCHSEGMENTS";
    case 165: return "DEBUGMONITORTOKEN";
    case 166: return "POINTSIZE_MAX";
    case 167: return "INDEXEDVERTEXBLENDENABLE";
    case 168: return "COLORWRITEENABLE";
    case 170: return "TWEENFACTOR";
    case 171: return "BLENDOP";
    case 172: return "POSITIONORDER";
    case 173: return "NORMALORDER";
    default: return nullptr;
    }
}

std::string TextureStageKeyName(int stage, int type) {
    char buf[64];
    switch (type) {
    case 1: std::snprintf(buf, sizeof(buf), "TSS%d.COLOROP", stage); return buf;
    case 2: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG1", stage); return buf;
    case 3: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG2", stage); return buf;
    case 4: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAOP", stage); return buf;
    case 5: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG1", stage); return buf;
    case 6: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG2", stage); return buf;
    case 7: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT00", stage); return buf;
    case 8: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT01", stage); return buf;
    case 9: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT10", stage); return buf;
    case 10: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT11", stage); return buf;
    case 11: std::snprintf(buf, sizeof(buf), "TSS%d.TEXCOORDINDEX", stage); return buf;
    case 13: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSU", stage); return buf;
    case 14: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSV", stage); return buf;
    case 15: std::snprintf(buf, sizeof(buf), "SAMP%d.BORDERCOLOR", stage); return buf;
    case 16: std::snprintf(buf, sizeof(buf), "SAMP%d.MAGFILTER", stage); return buf;
    case 17: std::snprintf(buf, sizeof(buf), "SAMP%d.MINFILTER", stage); return buf;
    case 18: std::snprintf(buf, sizeof(buf), "SAMP%d.MIPFILTER", stage); return buf;
    case 19: std::snprintf(buf, sizeof(buf), "SAMP%d.MIPMAPLODBIAS", stage); return buf;
    case 20: std::snprintf(buf, sizeof(buf), "SAMP%d.MAXMIPLEVEL", stage); return buf;
    case 21: std::snprintf(buf, sizeof(buf), "SAMP%d.MAXANISOTROPY", stage); return buf;
    case 22: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVLSCALE", stage); return buf;
    case 23: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVLOFFSET", stage); return buf;
    case 24: std::snprintf(buf, sizeof(buf), "TSS%d.TEXTURETRANSFORMFLAGS", stage); return buf;
    case 25: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSW", stage); return buf;
    case 26: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG0", stage); return buf;
    case 27: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG0", stage); return buf;
    case 28: std::snprintf(buf, sizeof(buf), "TSS%d.RESULTARG", stage); return buf;
    default: std::snprintf(buf, sizeof(buf), "TSS%d.%d", stage, type); return buf;
    }
}

const char* BlendName(int v) {
    switch (v) {
    case 1: return "ZERO";
    case 2: return "ONE";
    case 3: return "SRCCOLOR";
    case 4: return "INVSRCCOLOR";
    case 5: return "SRCALPHA";
    case 6: return "INVSRCALPHA";
    case 7: return "DESTALPHA";
    case 8: return "INVDESTALPHA";
    case 9: return "DESTCOLOR";
    case 10: return "INVDESTCOLOR";
    case 11: return "SRCALPHASAT";
    case 12: return "BOTHSRCALPHA";
    case 13: return "BOTHINVSRCALPHA";
    default: return nullptr;
    }
}

const char* CullName(int v) {
    switch (v) {
    case 1: return "NONE";
    case 2: return "CW";
    case 3: return "CCW";
    default: return nullptr;
    }
}

const char* FillName(int v) {
    switch (v) {
    case 1: return "POINT";
    case 2: return "WIREFRAME";
    case 3: return "SOLID";
    default: return nullptr;
    }
}

const char* CmpName(int v) {
    switch (v) {
    case 1: return "NEVER";
    case 2: return "LESS";
    case 3: return "EQUAL";
    case 4: return "LESSEQUAL";
    case 5: return "GREATER";
    case 6: return "NOTEQUAL";
    case 7: return "GREATEREQUAL";
    case 8: return "ALWAYS";
    default: return nullptr;
    }
}

const char* TextureOpName(int v) {
    switch (v) {
    case 1: return "DISABLE";
    case 2: return "SELECTARG1";
    case 3: return "SELECTARG2";
    case 4: return "MODULATE";
    case 5: return "MODULATE2X";
    case 6: return "MODULATE4X";
    case 7: return "ADD";
    case 8: return "ADDSIGNED";
    case 9: return "ADDSIGNED2X";
    case 10: return "SUBTRACT";
    case 11: return "ADDSMOOTH";
    case 12: return "BLENDDIFFUSEALPHA";
    case 13: return "BLENDTEXTUREALPHA";
    case 14: return "BLENDFACTORALPHA";
    case 15: return "BLENDTEXTUREALPHAPM";
    case 16: return "BLENDCURRENTALPHA";
    case 17: return "PREMODULATE";
    case 18: return "MODULATEALPHA_ADDCOLOR";
    case 19: return "MODULATECOLOR_ADDALPHA";
    case 20: return "MODULATEINVALPHA_ADDCOLOR";
    case 21: return "MODULATEINVCOLOR_ADDALPHA";
    case 22: return "BUMPENVMAP";
    case 23: return "BUMPENVMAPLUMINANCE";
    case 24: return "DOTPRODUCT3";
    case 25: return "MULTIPLYADD";
    case 26: return "LERP";
    default: return nullptr;
    }
}

const char* TextureFilterName(int v) {
    switch (v) {
    case 0: return "NONE";
    case 1: return "POINT";
    case 2: return "LINEAR";
    case 3: return "ANISOTROPIC";
    case 4: return "FLATCUBIC";
    case 5: return "GAUSSIANCUBIC";
    default: return nullptr;
    }
}

const char* TextureAddressName(int v) {
    switch (v) {
    case 1: return "WRAP";
    case 2: return "MIRROR";
    case 3: return "CLAMP";
    case 4: return "BORDER";
    case 5: return "MIRRORONCE";
    default: return nullptr;
    }
}

std::string FormatRenderStateJsonValue(unsigned int rs, int v) {
    const char* s = nullptr;
    if (rs == 19 || rs == 20) s = BlendName(v);
    else if (rs == 22) s = CullName(v);
    else if (rs == 8) s = FillName(v);
    else if (rs == 23 || rs == 25 || rs == 56) s = CmpName(v);
    else if (rs == 171) {
        switch (v) {
        case 1: s = "ADD"; break;
        case 2: s = "SUBTRACT"; break;
        case 3: s = "REVSUBTRACT"; break;
        case 4: s = "MIN"; break;
        case 5: s = "MAX"; break;
        default: break;
        }
    } else if (rs == 9) {
        switch (v) {
        case 1: s = "FLAT"; break;
        case 2: s = "GOURAUD"; break;
        case 3: s = "PHONG"; break;
        default: break;
        }
    }
    if (s) {
        return std::string("\"") + s + "\"";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

std::string FormatTssJsonValue(int type, int v) {
    const char* s = nullptr;
    if (type == 1 || type == 4) s = TextureOpName(v);
    else if (type == 16 || type == 17 || type == 18) s = TextureFilterName(v);
    else if (type == 13 || type == 14 || type == 25) s = TextureAddressName(v);
    if (s) {
        return std::string("\"") + s + "\"";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

std::array<float, 16> TransformToMat16(const RpTransform12& t) {
    auto clean = [](float v) -> float {
        if (!std::isfinite(v)) return 0.0f;
        return (v == 0.0f) ? 0.0f : v;
    };
    return {
        clean(t.e[0][0]), clean(t.e[0][1]), clean(t.e[0][2]), clean(t.tx),
        clean(t.e[1][0]), clean(t.e[1][1]), clean(t.e[1][2]), clean(t.ty),
        clean(t.e[2][0]), clean(t.e[2][1]), clean(t.e[2][2]), clean(t.tz),
        0.0f,             0.0f,             0.0f,             1.0f};
}

int InternDissectMatrix(const std::array<float, 16>& rawMat) {
    std::array<float, 16> m = rawMat;
    for (float& v : m) {
        if (!std::isfinite(v)) v = 0.0f;
        else if (v == 0.0f) v = 0.0f;
    }
    for (size_t i = 0; i < g_DissectMatrices.size(); ++i) {
        if (std::memcmp(g_DissectMatrices[i].data(), m.data(), sizeof(float) * 16) == 0) {
            return static_cast<int>(i);
        }
    }
    g_DissectMatrices.push_back(m);
    return static_cast<int>(g_DissectMatrices.size() - 1);
}

HRESULT SaveGray8PngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, uint8_t* grayData) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(&frame, nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat8bppGray;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    hr = frame->WritePixels(height, width, width * height, grayData);
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

bool LoadImageToBgraWic(IWICImagingFactory* factory, const std::string& path, uint32_t& outW,
                        uint32_t& outH, std::vector<uint8_t>& outBgra) {
    if (!factory) return false;
    const std::wstring wpath = ToWide(path);
    if (wpath.empty()) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr) || !decoder) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) return false;

    ComPtr<IWICFormatConverter> conv;
    hr = factory->CreateFormatConverter(&conv);
    if (FAILED(hr) || !conv) return false;

    hr = conv->Initialize(frame.ptr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
                          0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return false;

    UINT w = 0, h = 0;
    hr = conv->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0) return false;

    outW = w;
    outH = h;
    outBgra.resize(static_cast<size_t>(w) * h * 4);
    hr = conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(outBgra.size()), outBgra.data());
    if (FAILED(hr)) return false;
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
        outBgra[i * 4 + 3] = 0xFF;
    }
    return true;
}

void ComputeDiffAndMask(const uint8_t* prevBgra, const uint8_t* currBgra, uint32_t w, uint32_t h,
                        uint32_t tw, uint32_t th, uint64_t& outChanged, bool& outHasBbox,
                        double outBbox[4], std::vector<uint8_t>& diffBits,
                        std::vector<uint8_t>& maskGray) {
    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
    diffBits.resize(total);
    uint64_t changed = 0;
    uint32_t minX = w, minY = h, maxX = 0, maxY = 0;

    for (uint32_t y = 0; y < h; ++y) {
        const size_t rowBase = static_cast<size_t>(y) * w;
        const uint8_t* p0 = prevBgra + rowBase * 4;
        const uint8_t* p1 = currBgra + rowBase * 4;
        uint8_t* db = diffBits.data() + rowBase;
        for (uint32_t x = 0; x < w; ++x) {
            const bool diff = (p0[x * 4 + 0] != p1[x * 4 + 0]) ||
                              (p0[x * 4 + 1] != p1[x * 4 + 1]) ||
                              (p0[x * 4 + 2] != p1[x * 4 + 2]);
            if (diff) {
                db[x] = 1;
                ++changed;
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            } else {
                db[x] = 0;
            }
        }
    }

    outChanged = changed;
    if (changed > 0) {
        outHasBbox = true;
        outBbox[0] = static_cast<double>(minX) / static_cast<double>(w);
        outBbox[1] = static_cast<double>(minY) / static_cast<double>(h);
        outBbox[2] = static_cast<double>(maxX + 1) / static_cast<double>(w);
        outBbox[3] = static_cast<double>(maxY + 1) / static_cast<double>(h);
    } else {
        outHasBbox = false;
        outBbox[0] = outBbox[1] = outBbox[2] = outBbox[3] = 0.0;
    }

    maskGray.resize(static_cast<size_t>(tw) * static_cast<size_t>(th));
    for (uint32_t ty = 0; ty < th; ++ty) {
        const uint32_t y0 = (ty * h) / th;
        const uint32_t y1 = (std::max)(y0 + 1, ((ty + 1) * h) / th);
        for (uint32_t tx = 0; tx < tw; ++tx) {
            const uint32_t x0 = (tx * w) / tw;
            const uint32_t x1 = (std::max)(x0 + 1, ((tx + 1) * w) / tw);
            uint32_t cellChanged = 0;
            uint32_t cellTotal = 0;
            for (uint32_t y = y0; y < y1; ++y) {
                const uint8_t* db = diffBits.data() + static_cast<size_t>(y) * w;
                for (uint32_t x = x0; x < x1; ++x) {
                    cellChanged += db[x];
                    ++cellTotal;
                }
            }
            uint8_t val = 0;
            if (cellChanged > 0 && cellTotal > 0) {
                const uint32_t scaled = (cellChanged * 255u + cellTotal / 2u) / cellTotal;
                val = static_cast<uint8_t>((std::min)(255u, (std::max)(96u, scaled)));
            }
            maskGray[static_cast<size_t>(ty) * tw + tx] = val;
        }
    }
}

void SaveCandidateStageJpgIfNeeded(int drawNumber1Based) {
    if (drawNumber1Based <= 0) return;
    const size_t idx = static_cast<size_t>(drawNumber1Based - 1);
    if (idx >= g_DissectTmpSaved.size()) {
        g_DissectTmpSaved.resize(idx + 1, false);
    }
    if (g_DissectTmpSaved[idx]) return;
    if (g_DissectPrevBgra.empty() || g_DissectWidth == 0 || g_DissectHeight == 0) return;

    char rel[64];
    std::snprintf(rel, sizeof(rel), "d%04d.jpg", drawNumber1Based);
    const std::string fullPath = JoinPath(g_DissectTmpDir, rel);
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (SUCCEEDED(SaveBgraJpegWicFast(factory, fullPath, g_DissectWidth, g_DissectHeight,
                                      g_DissectPrevBgra.data(), g_DissectBgrScratch,
                                      kDissectStageJpegQuality))) {
        g_DissectTmpSaved[idx] = true;
    }
}

bool ShouldSavePrevCandidate(const DissectDrawRecord& prev, const DissectDrawRecord& cur,
                             int eventsBetween) {
    if (eventsBetween > 0) return true;
    if (prev.transforms.projection != cur.transforms.projection) return true;
    if (prev.rsZEnable != cur.rsZEnable || prev.rsZWriteEnable != cur.rsZWriteEnable) return true;
    if (prev.rsAlphaBlendEnable != cur.rsAlphaBlendEnable) return true;
    if (prev.renderTarget != cur.renderTarget) return true;
    if (prev.viewport != cur.viewport) return true;
    if (prev.stackAddrs != cur.stackAddrs) return true;
    return false;
}

void ResolveAllDissectSymbols() {
    std::vector<uintptr_t> uniqueAddrs;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        for (uintptr_t a : d.stackAddrs) {
            if (g_DissectSymCache.find(a) == g_DissectSymCache.end()) {
                g_DissectSymCache.emplace(a, DissectResolvedSymbol{});
                uniqueAddrs.push_back(a);
            }
        }
    }
    for (const DissectEventRecord& ev : g_DissectEvents) {
        for (uintptr_t a : ev.stackAddrs) {
            if (g_DissectSymCache.find(a) == g_DissectSymCache.end()) {
                g_DissectSymCache.emplace(a, DissectResolvedSymbol{});
                uniqueAddrs.push_back(a);
            }
        }
    }

    const HANDLE proc = GetCurrentProcess();
    const std::string symSearchPath = GetExeDir();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    const BOOL symOk = SymInitialize(proc, symSearchPath.c_str(), TRUE);

    uint8_t symBuf[sizeof(SYMBOL_INFO) + MAX_SYM_NAME] = {};
    for (uintptr_t addr : uniqueAddrs) {
        DissectResolvedSymbol res;
        HMODULE mod = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(addr), &mod) &&
            mod) {
            uintptr_t b = 0, e = 0;
            res.module = ExtractModuleRange(mod, b, e);
        }
        if (symOk) {
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuf);
            std::memset(symBuf, 0, sizeof(symBuf));
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = MAX_SYM_NAME;
            DWORD64 disp64 = 0;
            if (SymFromAddr(proc, static_cast<DWORD64>(addr), &disp64, sym) && sym->Name[0] != '\0') {
                res.function = sym->Name;
                res.hasFunction = true;
            }
            IMAGEHLP_LINE64 lineInfo{};
            lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
            DWORD disp32 = 0;
            if (SymGetLineFromAddr64(proc, static_cast<DWORD64>(addr), &disp32, &lineInfo) &&
                lineInfo.FileName) {
                res.file = NormalizeRepoSourcePath(lineInfo.FileName);
                if (!res.file.empty() && lineInfo.LineNumber > 0) {
                    res.line = static_cast<int>(lineInfo.LineNumber);
                    res.hasLine = true;
                }
            }
        }
        g_DissectSymCache[addr] = std::move(res);
    }
    if (symOk) {
        SymCleanup(proc);
    }
}

bool ContainsCaseInsensitive(const std::string& hay, const char* needle) {
    return ToLower(hay).find(ToLower(needle)) != std::string::npos;
}

bool IsOrthoProjection(int projIdx) {
    if (projIdx < 0 || static_cast<size_t>(projIdx) >= g_DissectMatrices.size()) return false;
    const auto& m = g_DissectMatrices[static_cast<size_t>(projIdx)];
    return (std::fabs(m[14]) < 1e-4f && std::fabs(m[15] - 1.0f) < 1e-4f);
}

bool HasExplicitHudCaller(const DissectDrawRecord& d) {
    for (uintptr_t addr : d.stackAddrs) {
        auto it = g_DissectSymCache.find(addr);
        if (it == g_DissectSymCache.end()) continue;
        const std::string& fn = it->second.function;
        if (ContainsCaseInsensitive(fn, "CHUD_Core") ||
            ContainsCaseInsensitive(fn, "Win3DDrawAll") ||
            ContainsCaseInsensitive(fn, "Win3DImmed") ||
            ContainsCaseInsensitive(fn, "UIOverlay") ||
            ContainsCaseInsensitive(fn, "NNMontage") ||
            ContainsCaseInsensitive(fn, "DrawFade") ||
            ContainsCaseInsensitive(fn, "DrawWidescreen") ||
            ContainsCaseInsensitive(fn, "CNNTextControl") ||
            ContainsCaseInsensitive(fn, "CWinControl") ||
            ContainsCaseInsensitive(fn, "MouseFrameUpdate")) {
            return true;
        }
        // CHUDCamera::DrawSceneAndHUD wraps the entire 3D space scene too; only match inner HUD methods.
        if (ContainsCaseInsensitive(fn, "CHUDCamera::") &&
            !ContainsCaseInsensitive(fn, "CHUDCamera::DrawSceneAndHUD")) {
            return true;
        }
    }
    return false;
}

std::string InferSubsystemBucket(const DissectDrawRecord& d, bool afterHudClear) {
    if (afterHudClear || HasExplicitHudCaller(d)) {
        return "hud";
    }
    for (uintptr_t addr : d.stackAddrs) {
        auto it = g_DissectSymCache.find(addr);
        if (it == g_DissectSymCache.end()) continue;
        const std::string& fn = it->second.function;
        const std::string& mod = it->second.module;
        if (ContainsCaseInsensitive(fn, "StarSphere") ||
            ContainsCaseInsensitive(fn, "CBackdropMaterial") ||
            ContainsCaseInsensitive(fn, "TexturePanel")) {
            return "background_backdrop";
        }
        // In optimized builds the billboard draw inlines into CliAsteroid::Tick.
        // BatchFlush still identifies it before the field switches to mesh draws.
        if (ContainsCaseInsensitive(fn, "BatchFlush") ||
            ContainsCaseInsensitive(fn, "AsteroidBillboard")) return "asteroid_billboards";
        if (ContainsCaseInsensitive(fn, "CliAsteroid::DrawCube") ||
            ContainsCaseInsensitive(fn, "CliAsteroid::DrawNearField")) return "asteroid_cubes";
        if (ContainsCaseInsensitive(fn, "CliDynamicAsteroid")) return "asteroid_dynamic";
        if (ContainsCaseInsensitive(fn, "CNebulaEffect::DrawFillSheets")) return "nebula_fill";
        if (ContainsCaseInsensitive(fn, "CNebulaEffect::DrawExteriorBits")) return "nebula_exterior";
        if (ContainsCaseInsensitive(fn, "AsteroidBand") ||
            ContainsCaseInsensitive(fn, "CliAsteroid") ||
            ContainsCaseInsensitive(fn, "CNebulaEffect")) {
            return "background_far";
        }
        if (ToLower(mod) == "alchemy.dll" ||
            ContainsCaseInsensitive(fn, "SpaceEffects") ||
            ContainsCaseInsensitive(fn, "EffectVertexBatch") ||
            ContainsCaseInsensitive(fn, "CFXEffectObject") ||
            ContainsCaseInsensitive(fn, "ScreenQuadBatchNode") ||
            ContainsCaseInsensitive(fn, "Fx")) {
            return "effects";
        }
    }
    if (d.rsZEnable == 0 && d.rsZWriteEnable == 0) {
        return "background_backdrop";
    }
    if (IsOrthoProjection(d.transforms.projection) && afterHudClear) {
        return "hud";
    }
    return "scene";
}

// What a stage draws, named from the functions on its draws' call stacks: the first entry of this
// table that a draw's stack holds names that draw; the names that cover at least a fifth of the
// stage's draws (at most three, the most frequent first) make the label. Checked in order, so a
// specific function comes before the general path it runs on.
struct DissectCallerLabel {
    const char* function;
    const char* label;
};

const DissectCallerLabel kDissectCallerLabels[] = {
    {"StarGlowDesc::DrawBillboard", "sun glow"},
    {"SpikeDesc", "sun flare spikes"},
    {"CStarSphere::Draw", "sun"},
    {"StarSphereDraw", "star sphere"},
    {"CBackdropMaterial", "star sphere"},
    {"AsteroidBand", "far asteroid band"},
    {"DrawFarPiece", "far asteroid field pieces"},
    {"BatchFlush", "asteroid billboards"},
    {"AsteroidBillboard", "asteroid billboards"},
    {"CliDynamicAsteroid", "drifting asteroids"},
    {"CliAsteroid::DrawCube", "asteroid field rocks"},
    {"CliAsteroid", "asteroid field"},
    {"NebulaClouds", "nebula cloud puffs"},
    {"DrawFillSheets", "nebula fill sheets"},
    {"DrawExteriorBits", "nebula exterior billboards"},
    {"DrawFogShell", "nebula fog shells"},
    {"Lightning", "nebula lightning"},
    {"CNebulaEffect", "nebula"},
    {"TexturePanel", "texture panels"},
    {"CAtmosphereMaterial", "planet atmosphere"},
    {"CSphereAnim", "planet surface"},
    {"EffectVertexBatch", "weapon bolts (code beams)"},
    {"CBeamEffect", "weapon bolts (code beams)"},
    {"AlchemyImpl", "particle effects"},
    {"CParticleEffect", "particle effects"},
    {"CTradeLaneEffect", "trade lane effects"},
    {"MouseFrameUpdate", "mouse cursor"},
    {"MouseCursor", "mouse cursor"},
    {"UIOverlayPrepPipeline", "interface text"},
    {"CHUD_Steer", "HUD steering marks"},
    {"SubmitWin3DEngineInstance", "interface meshes"},
    {"CHUDCamera::DrawScene", "HUD elements"},
    {"HUDElementListRender", "HUD elements"},
    {"NNMontageFlushButtons", "interface buttons"},
    {"CHUD_Core::DrawBars", "HUD bars"},
    {"CHUD", "HUD elements"},
    {"Win3DDrawAll", "interface controls"},
    {"ImmedBatcher::Flush", "immediate-mode batch"},
    {"CDeformableCostume", "characters"},
    {"Costume", "characters"},
    {"CDeformable", "characters"},
    {"CDfm", "characters"},
    {"Dfm", "characters"},
    {"CRoom", "room"},
    {"BaseRoom", "room"},
    {"CClientShipGameobj", "ships"},
    {"CClientSolarGameobj", "solars"},
    {"CFVMeshPart::Draw", "meshes"},
    {"ScreenQuadFlush", "screen quads"},
};

std::string LabelStageFromCallers(const DissectStageRecord& st) {
    const size_t entries = sizeof(kDissectCallerLabels) / sizeof(kDissectCallerLabels[0]);
    std::map<std::string, int> votes;
    std::vector<std::string> order;
    int count = 0;
    for (int dIdx = st.firstDraw; dIdx <= st.lastDraw; ++dIdx) {
        const DissectDrawRecord& d = g_DissectDraws[static_cast<size_t>(dIdx - 1)];
        ++count;
        const char* found = nullptr;
        for (size_t e = 0; e < entries && found == nullptr; ++e) {
            for (uintptr_t addr : d.stackAddrs) {
                const auto it = g_DissectSymCache.find(addr);
                if (it != g_DissectSymCache.end() && it->second.hasFunction &&
                    it->second.function.find(kDissectCallerLabels[e].function) != std::string::npos) {
                    found = kDissectCallerLabels[e].label;
                    break;
                }
            }
        }
        if (found == nullptr) continue;
        if (votes[found]++ == 0) order.push_back(found);
    }
    std::vector<std::pair<int, std::string>> ranked;
    for (size_t i = 0; i < order.size(); ++i) {
        const int v = votes[order[i]];
        if (v * 5 >= count) ranked.emplace_back(-v * 1000 + static_cast<int>(i), order[i]);
    }
    std::sort(ranked.begin(), ranked.end());
    // The general mesh path names nothing when a more specific name is there.
    if (ranked.size() > 1) {
        ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                                    [](const std::pair<int, std::string>& r) { return r.second == "meshes"; }),
                     ranked.end());
    }
    std::string label;
    for (size_t i = 0; i < ranked.size() && i < 3; ++i) {
        label += (i == 0 ? "" : ", ") + ranked[i].second;
    }
    if (!label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
    return label;
}

void ClassifyAndLabelStage(DissectStageRecord& st, int firstHudClearDraw) {
    const int first = st.firstDraw;
    const int last = st.lastDraw;
    int count = 0;
    int alphaOn = 0;
    int zWriteOn = 0;
    int zEnableOn = 0;
    int additive = 0;
    int bgVotes = 0;
    int farBgVotes = 0;
    int fxVotes = 0;
    int hudVotes = 0;
    int orthoVotes = 0;
    int customVpVotes = 0;
    bool anyAfterHudClear = false;
    std::map<std::string, int> callerCounts;
    bool hasStarSphere = false;
    bool hasBackdrop = false;
    bool hasFarField = false;
    bool hasPlanetOrSolar = false;
    bool hasShipOrMesh = false;
    bool hasBeamOrThruster = false;

    for (int dIdx = first; dIdx <= last; ++dIdx) {
        const DissectDrawRecord& d = g_DissectDraws[static_cast<size_t>(dIdx - 1)];
        ++count;
        if (d.rsAlphaBlendEnable != 0) ++alphaOn;
        if (d.rsZWriteEnable != 0) ++zWriteOn;
        if (d.rsZEnable != 0) ++zEnableOn;
        if (d.rsAlphaBlendEnable != 0 && d.rsDestBlend == 2) ++additive;
        if (IsOrthoProjection(d.transforms.projection)) ++orthoVotes;
        if (d.viewport.w > 0 && d.viewport.h > 0 &&
            (d.viewport.x != 0 || d.viewport.y != 0 ||
             d.viewport.w != static_cast<int>(g_DissectWidth) ||
             d.viewport.h != static_cast<int>(g_DissectHeight))) {
            ++customVpVotes;
        }

        const bool afterHudClear = (firstHudClearDraw > 0 && dIdx > firstHudClearDraw);
        if (afterHudClear) anyAfterHudClear = true;
        const std::string bucket = InferSubsystemBucket(d, afterHudClear);
        if (bucket == "background_backdrop") ++bgVotes;
        else if (bucket == "background_far" || bucket == "nebula_fill" || bucket == "nebula_exterior") {
            ++bgVotes;
            ++farBgVotes;
        } else if (bucket == "effects") ++fxVotes;
        else if (bucket == "hud") ++hudVotes;

        std::vector<std::string> seenInDraw;
        for (size_t k = 0; k < d.stackAddrs.size(); ++k) {
            auto it = g_DissectSymCache.find(d.stackAddrs[k]);
            if (it == g_DissectSymCache.end()) continue;
            const DissectResolvedSymbol& sym = it->second;
            const std::string& labelName =
                sym.hasFunction ? sym.function : (sym.module.empty() ? std::string("unknown") : sym.module);
            if (ContainsCaseInsensitive(labelName, "StarSphere")) hasStarSphere = true;
            if (ContainsCaseInsensitive(labelName, "CBackdropMaterial") ||
                ContainsCaseInsensitive(labelName, "TexturePanel")) hasBackdrop = true;
            if (ContainsCaseInsensitive(labelName, "AsteroidBand") ||
                ContainsCaseInsensitive(labelName, "CliAsteroid") ||
                ContainsCaseInsensitive(labelName, "CNebulaEffect")) hasFarField = true;
            if (ContainsCaseInsensitive(labelName, "Solar") ||
                ContainsCaseInsensitive(labelName, "Planet") ||
                ContainsCaseInsensitive(labelName, "CSphereAnim")) hasPlanetOrSolar = true;
            if (ContainsCaseInsensitive(labelName, "Ship") ||
                ContainsCaseInsensitive(labelName, "FVMesh") ||
                ContainsCaseInsensitive(labelName, "MaterialBatcher")) hasShipOrMesh = true;
            if (ContainsCaseInsensitive(labelName, "Beam") ||
                ContainsCaseInsensitive(labelName, "Alchemy") ||
                ContainsCaseInsensitive(labelName, "Effect") ||
                ToLower(sym.module) == "alchemy.dll") hasBeamOrThruster = true;

            if (k < 3) {
                if (std::find(seenInDraw.begin(), seenInDraw.end(), labelName) == seenInDraw.end()) {
                    seenInDraw.push_back(labelName);
                    callerCounts[labelName] += (k == 0) ? 3 : ((k == 1) ? 2 : 1);
                }
            }
        }
    }

    std::vector<std::pair<int, std::string>> ranked;
    for (const auto& kv : callerCounts) {
        ranked.emplace_back(-kv.second, kv.first);
    }
    std::sort(ranked.begin(), ranked.end());
    for (size_t i = 0; i < ranked.size() && i < 3; ++i) {
        st.dominantCallers.push_back(ranked[i].second);
    }

    if (hudVotes * 2 >= count || (anyAfterHudClear && orthoVotes * 2 >= count)) {
        st.kind = "hud";
        if (customVpVotes * 2 >= count && orthoVotes * 2 < count) {
            st.label = "HUD inset view (target wireframe or comm portrait)";
        } else if (orthoVotes * 2 >= count) {
            st.label = "2D HUD overlays, text, and reticle";
        } else {
            st.label = "3D HUD frames, brackets, and gauges";
        }
    } else if (bgVotes * 2 >= count || (st.index == 0 && zEnableOn == 0 && zWriteOn == 0)) {
        st.kind = "background";
        if (farBgVotes * 2 >= count || (hasFarField && !hasStarSphere && !hasBackdrop)) {
            st.label = "Far asteroid bands and nebula fog shells";
        } else if (hasStarSphere || hasBackdrop) {
            st.label = "Star sphere and nebula backdrop";
        } else {
            st.label = "Star sphere, nebula, and space dust background";
        }
    } else if (fxVotes * 2 >= count || hasBeamOrThruster ||
               (zEnableOn > 0 && zWriteOn == 0 && additive * 2 >= count)) {
        st.kind = "effects";
        st.label = (additive * 2 >= count) ? "Additive thruster plumes, weapon bolts, and particle effects"
                                           : "Particle, beam, and thruster effects";
    } else if (zWriteOn == 0 && alphaOn * 2 > count) {
        st.kind = "scene_alpha";
        st.label = "Translucent scene geometry and planetary atmosphere";
    } else if (zEnableOn > 0) {
        st.kind = "scene_opaque";
        if (hasPlanetOrSolar && !hasShipOrMesh) {
            st.label = "Opaque planets and large solars";
        } else {
            st.label = "Opaque meshes";
        }
    } else {
        st.kind = "other";
        st.label = "Other draw pass";
    }
    // An inset view (its own viewport) keeps the label above.
    const bool inset = st.kind == "hud" && customVpVotes * 2 >= count && orthoVotes * 2 < count;
    const std::string named = inset ? std::string() : LabelStageFromCallers(st);
    if (!named.empty()) {
        st.label = named;
    }
}

std::vector<DissectStageRecord> BuildDissectStages() {
    std::vector<DissectStageRecord> stages;
    if (g_DissectDraws.empty()) return stages;

    int firstHudClearDraw = 0;
    for (const DissectEventRecord& ev : g_DissectEvents) {
        if (ev.afterDraw > 0 && ev.type == "clear") {
            firstHudClearDraw = ev.afterDraw;
            break;
        }
    }

    auto hadClearBetween = [&](int prevDrawN, int curDrawN) -> bool {
        for (const DissectEventRecord& ev : g_DissectEvents) {
            if (ev.afterDraw >= prevDrawN && ev.afterDraw < curDrawN && ev.type == "clear") {
                return true;
            }
        }
        return false;
    };

    struct RawGroup {
        int firstDraw = 1;
        int lastDraw = 1;
        std::string reason;
        std::string bucket;
        int projIdx = -1;
        int zEnable = 1;
        int zWrite = 1;
        int alpha = 0;
        void* rt = nullptr;
        DissectViewport vp;
    };

    std::vector<RawGroup> groups;
    for (size_t i = 0; i < g_DissectDraws.size(); ++i) {
        const DissectDrawRecord& d = g_DissectDraws[i];
        const bool afterHudClear = (firstHudClearDraw > 0 && d.n > firstHudClearDraw);
        const std::string bucket = InferSubsystemBucket(d, afterHudClear);
        if (i == 0) {
            RawGroup g;
            g.firstDraw = d.n;
            g.lastDraw = d.n;
            g.reason = "first draw";
            g.bucket = bucket;
            g.projIdx = d.transforms.projection;
            g.zEnable = d.rsZEnable;
            g.zWrite = d.rsZWriteEnable;
            g.alpha = d.rsAlphaBlendEnable;
            g.rt = d.renderTarget;
            g.vp = d.viewport;
            groups.push_back(g);
            continue;
        }

        RawGroup& prev = groups.back();
        std::string reason;
        if (d.renderTarget != prev.rt) {
            reason = "render target change";
        } else if (hadClearBetween(prev.lastDraw, d.n)) {
            reason = "z-state change";
        } else if (d.viewport != prev.vp ||
                   IsOrthoProjection(d.transforms.projection) != IsOrthoProjection(prev.projIdx)) {
            reason = "projection change";
        } else if (d.rsZEnable != prev.zEnable || d.rsZWriteEnable != prev.zWrite) {
            reason = "z-state change";
        } else if (bucket != prev.bucket) {
            reason = "caller change";
        }

        if (reason.empty()) {
            prev.lastDraw = d.n;
        } else {
            RawGroup g;
            g.firstDraw = d.n;
            g.lastDraw = d.n;
            g.reason = reason;
            g.bucket = bucket;
            g.projIdx = d.transforms.projection;
            g.zEnable = d.rsZEnable;
            g.zWrite = d.rsZWriteEnable;
            g.alpha = d.rsAlphaBlendEnable;
            g.rt = d.renderTarget;
            g.vp = d.viewport;
            groups.push_back(g);
        }
    }

    // Merge tiny transient toggles (<= 2 draws sandwiched by matching Z/bucket neighbors without clear).
    bool changed = true;
    while (changed && groups.size() > 1) {
        changed = false;
        for (size_t i = 1; i + 1 < groups.size(); ++i) {
            const int len = groups[i].lastDraw - groups[i].firstDraw + 1;
            // Each nebula submits a fill and an outline in alternating single draws.
            // Keep them separate so the viewer can step through the individual clouds.
            if (groups[i].bucket == "nebula_fill" || groups[i].bucket == "nebula_exterior") continue;
            if (len <= 2 && groups[i - 1].bucket == groups[i + 1].bucket &&
                groups[i - 1].rt == groups[i + 1].rt &&
                groups[i - 1].vp == groups[i + 1].vp &&
                groups[i - 1].zEnable == groups[i + 1].zEnable &&
                groups[i - 1].zWrite == groups[i + 1].zWrite &&
                IsOrthoProjection(groups[i - 1].projIdx) == IsOrthoProjection(groups[i + 1].projIdx) &&
                !hadClearBetween(groups[i - 1].lastDraw, groups[i + 1].firstDraw)) {
                groups[i - 1].lastDraw = groups[i + 1].lastDraw;
                groups.erase(groups.begin() + static_cast<ptrdiff_t>(i),
                             groups.begin() + static_cast<ptrdiff_t>(i + 2));
                changed = true;
                break;
            }
        }
    }

    // Merge adjacent HUD groups that share the same viewport and ortho/persp mode.
    changed = true;
    while (changed && groups.size() > 1) {
        changed = false;
        for (size_t i = 0; i + 1 < groups.size(); ++i) {
            if (groups[i].bucket == "hud" && groups[i + 1].bucket == "hud" &&
                groups[i].rt == groups[i + 1].rt && groups[i].vp == groups[i + 1].vp &&
                IsOrthoProjection(groups[i].projIdx) == IsOrthoProjection(groups[i + 1].projIdx) &&
                !hadClearBetween(groups[i].lastDraw, groups[i + 1].firstDraw)) {
                groups[i].lastDraw = groups[i + 1].lastDraw;
                groups.erase(groups.begin() + static_cast<ptrdiff_t>(i + 1));
                changed = true;
                break;
            }
        }
    }

    stages.reserve(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        DissectStageRecord st;
        char idBuf[16];
        char imgBuf[64];
        std::snprintf(idBuf, sizeof(idBuf), "s%02u", static_cast<unsigned int>(i + 1));
        std::snprintf(imgBuf, sizeof(imgBuf), "stages/s%02u.jpg", static_cast<unsigned int>(i + 1));
        st.id = idBuf;
        st.index = static_cast<int>(i);
        st.reason = groups[i].reason;
        st.firstDraw = groups[i].firstDraw;
        st.lastDraw = groups[i].lastDraw;
        st.imageRel = imgBuf;
        ClassifyAndLabelStage(st, firstHudClearDraw);
        stages.push_back(std::move(st));
    }

    for (const DissectStageRecord& st : stages) {
        for (int d = st.firstDraw; d <= st.lastDraw; ++d) {
            g_DissectDraws[static_cast<size_t>(d - 1)].stageId = st.id;
        }
    }
    return stages;
}

uint64_t GetFileSizeBytes(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    return (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

bool GenerateAssemblyMp4(const std::string& outPath, const std::vector<DissectStageRecord>& stages,
                         uint32_t vw, uint32_t vh, uint32_t fps, uint32_t bitrate) {
    if (g_DissectDraws.empty()) return false;
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (!factory) return false;

    vw = (std::max)(64u, vw & ~1u);
    vh = (std::max)(64u, vh & ~1u);
    fps = (std::max)(1u, (std::min)(60u, fps));

    struct FramePlanItem {
        std::string filePath;
        int holdFrames = 1;
    };
    std::vector<FramePlanItem> plan;

    const int nDraws = static_cast<int>(g_DissectDraws.size());
    std::vector<bool> mustInclude(static_cast<size_t>(nDraws), false);
    std::map<int, std::string> stageEndImage;
    for (const DissectStageRecord& st : stages) {
        if (st.firstDraw >= 1 && st.firstDraw <= nDraws) {
            mustInclude[static_cast<size_t>(st.firstDraw - 1)] = true;
        }
        if (st.lastDraw >= 1 && st.lastDraw <= nDraws) {
            mustInclude[static_cast<size_t>(st.lastDraw - 1)] = true;
            stageEndImage[st.lastDraw] = JoinPath(g_DissectBundleDir, st.imageRel);
        }
    }

    const int targetDrawSlots = 200;
    const double step =
        (nDraws > targetDrawSlots) ? static_cast<double>(nDraws) / targetDrawSlots : 1.0;
    double nextPick = 1.0;
    const int perDrawHold = (nDraws < 90) ? 2 : 1;

    for (int d = 1; d <= nDraws; ++d) {
        const auto itEnd = stageEndImage.find(d);
        if (itEnd != stageEndImage.end()) {
            plan.push_back({itEnd->second, 10});
            while (nextPick <= static_cast<double>(d)) {
                nextPick += step;
            }
            continue;
        }
        bool pick = mustInclude[static_cast<size_t>(d - 1)];
        if (static_cast<double>(d) >= nextPick - 1e-6) {
            pick = true;
            while (nextPick <= static_cast<double>(d)) {
                nextPick += step;
            }
        }
        if (pick) {
            plan.push_back(
                {JoinPath(g_DissectBundleDir, g_DissectDraws[static_cast<size_t>(d - 1)].thumbRel),
                 perDrawHold});
        }
    }
    plan.push_back({JoinPath(g_DissectBundleDir, "final.png"), 24});

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (comHr == S_OK) {
        g_ComInitializedByProbe = true;
    }
    if (!g_MfStarted) {
        if (FAILED(MFStartup(MF_VERSION))) {
            return false;
        }
        g_MfStarted = true;
    }

    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return false;

    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    if (attr) {
        attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    IMFSinkWriter* writer = nullptr;
    HRESULT hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attr, &writer);
    if (attr) attr->Release();
    if (FAILED(hr) || !writer) return false;

    DWORD streamIdx = 0;
    IMFMediaType* outType = nullptr;
    hr = MFCreateMediaType(&outType);
    if (SUCCEEDED(hr) && outType) {
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, vw, vh);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(outType, &streamIdx);
        outType->Release();
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType* inType = nullptr;
        hr = MFCreateMediaType(&inType);
        if (SUCCEEDED(hr) && inType) {
            inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, vw, vh);
            MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            inType->SetUINT32(MF_MT_DEFAULT_STRIDE, vw * 4);
            hr = writer->SetInputMediaType(streamIdx, inType, nullptr);
            inType->Release();
        }
    }
    if (SUCCEEDED(hr)) {
        hr = writer->BeginWriting();
    }
    if (FAILED(hr)) {
        writer->Release();
        return false;
    }

    const LONGLONG frameDur100ns = 10000000LL / static_cast<LONGLONG>(fps);
    LONGLONG curTime100ns = 0;
    std::vector<uint8_t> loadedBgra;
    std::vector<uint8_t> scaledBgra(static_cast<size_t>(vw) * vh * 4);
    const DWORD dstStride = vw * 4;
    const DWORD dstBytes = dstStride * vh;

    for (const FramePlanItem& item : plan) {
        uint32_t iw = 0, ih = 0;
        if (!LoadImageToBgraWic(factory, item.filePath, iw, ih, loadedBgra)) {
            continue;
        }
        DownscaleBgraBilinear(loadedBgra.data(), iw, ih, scaledBgra.data(), vw, vh);
        for (int rep = 0; rep < item.holdFrames; ++rep) {
            IMFMediaBuffer* buf = nullptr;
            hr = MFCreateMemoryBuffer(dstBytes, &buf);
            if (FAILED(hr) || !buf) break;
            BYTE* dstPtr = nullptr;
            hr = buf->Lock(&dstPtr, nullptr, nullptr);
            if (SUCCEEDED(hr) && dstPtr) {
                MFCopyImage(dstPtr, static_cast<LONG>(dstStride), scaledBgra.data(),
                            static_cast<LONG>(dstStride), dstStride, vh);
                buf->Unlock();
                buf->SetCurrentLength(dstBytes);
            }
            IMFSample* sample = nullptr;
            if (SUCCEEDED(hr)) {
                hr = MFCreateSample(&sample);
            }
            if (SUCCEEDED(hr) && sample) {
                sample->AddBuffer(buf);
                sample->SetSampleTime(curTime100ns);
                sample->SetSampleDuration(frameDur100ns);
                writer->WriteSample(streamIdx, sample);
                sample->Release();
                curTime100ns += frameDur100ns;
            }
            buf->Release();
        }
    }

    hr = writer->Finalize();
    writer->Release();
    return SUCCEEDED(hr);
}

void WriteDissectFrameJson(const std::string& jsonPath, const std::vector<DissectStageRecord>& stages,
                           bool hasAssemblyVideo) {
    EnsureParentDirectories(jsonPath);
    FILE* f = std::fopen(jsonPath.c_str(), "wb");
    if (!f) return;

    auto writeFloat = [&](float v) {
        if (!std::isfinite(v) || v == 0.0f) v = 0.0f;
        std::fprintf(f, "%.7g", static_cast<double>(v));
    };

    const char* bbFmt = PixelFormatName(static_cast<int>(g_DissectPfId));
    if (!bbFmt) bbFmt = "X8R8G8B8";

    std::fprintf(f, "{\n");
    std::fprintf(f, "  \"schemaVersion\": 1,\n");
    std::fprintf(f, "  \"kind\": \"fl-frame-capture\",\n");
    std::fprintf(f, "  \"capture\": {\n");
    std::fprintf(f, "    \"scenario\": \"%s\",\n", JsonEscape(g_ScenarioRelPath).c_str());
    std::fprintf(f, "    \"frameIndex\": %d,\n", g_DissectFrameIndex);
    std::fprintf(f, "    \"width\": %u,\n", g_DissectWidth);
    std::fprintf(f, "    \"height\": %u,\n", g_DissectHeight);
    std::fprintf(f, "    \"thumbWidth\": %u,\n", g_DissectThumbW);
    std::fprintf(f, "    \"thumbHeight\": %u,\n", g_DissectThumbH);
    std::fprintf(f, "    \"pixelFormat\": \"%s\",\n", bbFmt);
    std::fprintf(f, "    \"final\": \"final.png\",\n");
    if (hasAssemblyVideo) {
        std::fprintf(f, "    \"assemblyVideo\": \"assembly.mp4\",\n");
    } else {
        std::fprintf(f, "    \"assemblyVideo\": null,\n");
    }
    std::fprintf(f, "    \"drawCount\": %u,\n", static_cast<unsigned int>(g_DissectDraws.size()));
    std::fprintf(f, "    \"stageCount\": %u\n", static_cast<unsigned int>(stages.size()));
    std::fprintf(f, "  },\n");

    std::fprintf(f, "  \"stages\": [\n");
    for (size_t i = 0; i < stages.size(); ++i) {
        const DissectStageRecord& st = stages[i];
        std::fprintf(f, "    {\n");
        std::fprintf(f, "      \"id\": \"%s\",\n", JsonEscape(st.id).c_str());
        std::fprintf(f, "      \"index\": %d,\n", st.index);
        std::fprintf(f, "      \"label\": \"%s\",\n", JsonEscape(st.label).c_str());
        std::fprintf(f, "      \"kind\": \"%s\",\n", JsonEscape(st.kind).c_str());
        std::fprintf(f, "      \"reason\": \"%s\",\n", JsonEscape(st.reason).c_str());
        std::fprintf(f, "      \"firstDraw\": %d,\n", st.firstDraw);
        std::fprintf(f, "      \"lastDraw\": %d,\n", st.lastDraw);
        std::fprintf(f, "      \"image\": \"%s\",\n", JsonEscape(st.imageRel).c_str());
        std::fprintf(f, "      \"dominantCallers\": [");
        for (size_t c = 0; c < st.dominantCallers.size(); ++c) {
            std::fprintf(f, "%s\"%s\"", (c > 0) ? ", " : "",
                         JsonEscape(st.dominantCallers[c]).c_str());
        }
        std::fprintf(f, "]\n");
        std::fprintf(f, "    }%s\n", (i + 1 < stages.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    auto writeStackArray = [&](const std::vector<uintptr_t>& addrs, const char* indent) {
        std::fprintf(f, "[\n");
        for (size_t k = 0; k < addrs.size(); ++k) {
            const DissectResolvedSymbol& sym = g_DissectSymCache[addrs[k]];
            std::fprintf(f, "%s  { \"module\": \"%s\", \"function\": ", indent,
                         JsonEscape(sym.module.empty() ? "unknown" : sym.module).c_str());
            if (sym.hasFunction) {
                std::fprintf(f, "\"%s\"", JsonEscape(sym.function).c_str());
            } else {
                std::fprintf(f, "null");
            }
            std::fprintf(f, ", \"file\": ");
            if (sym.hasLine && !sym.file.empty()) {
                std::fprintf(f, "\"%s\", \"line\": %d", JsonEscape(sym.file).c_str(), sym.line);
            } else {
                std::fprintf(f, "null, \"line\": null");
            }
            std::fprintf(f, ", \"symbolId\": null }%s\n", (k + 1 < addrs.size()) ? "," : "");
        }
        std::fprintf(f, "%s]", indent);
    };

    std::fprintf(f, "  \"draws\": [\n");
    for (size_t i = 0; i < g_DissectDraws.size(); ++i) {
        const DissectDrawRecord& d = g_DissectDraws[i];
        std::fprintf(f, "    {\n");
        std::fprintf(f, "      \"n\": %d,\n", d.n);
        std::fprintf(f, "      \"stage\": \"%s\",\n", JsonEscape(d.stageId).c_str());
        std::fprintf(f, "      \"api\": \"%s\",\n", JsonEscape(d.api).c_str());
        std::fprintf(f, "      \"prim\": \"%s\",\n", JsonEscape(d.primName).c_str());
        std::fprintf(f, "      \"primCount\": %u,\n", d.primCount);
        if (d.hasVertexCount) {
            std::fprintf(f, "      \"vertexCount\": %u,\n", d.vertexCount);
        } else {
            std::fprintf(f, "      \"vertexCount\": null,\n");
        }
        if (d.hasIndexCount) {
            std::fprintf(f, "      \"indexCount\": %u,\n", d.indexCount);
        } else {
            std::fprintf(f, "      \"indexCount\": null,\n");
        }
        if (d.hasFvf) {
            std::fprintf(f, "      \"fvf\": \"0x%08x\",\n", d.fvf);
        } else {
            std::fprintf(f, "      \"fvf\": null,\n");
        }

        const std::string srcBlendStr = FormatRenderStateJsonValue(19, d.rsSrcBlend);
        const std::string dstBlendStr = FormatRenderStateJsonValue(20, d.rsDestBlend);
        const std::string cullStr = FormatRenderStateJsonValue(22, d.rsCullMode);
        const std::string fillStr = FormatRenderStateJsonValue(8, d.rsFillMode);
        std::fprintf(
            f,
            "      \"state\": { \"ZENABLE\": %d, \"ZWRITEENABLE\": %d, \"ALPHABLENDENABLE\": %d, \"SRCBLEND\": %s, \"DESTBLEND\": %s, \"CULLMODE\": %s, \"FILLMODE\": %s, \"LIGHTING\": %d, \"FOGENABLE\": %d, \"ALPHATESTENABLE\": %d },\n",
            d.rsZEnable, d.rsZWriteEnable, d.rsAlphaBlendEnable, srcBlendStr.c_str(),
            dstBlendStr.c_str(), cullStr.c_str(), fillStr.c_str(), d.rsLighting, d.rsFogEnable,
            d.rsAlphaTestEnable);

        std::fprintf(f, "      \"stateDelta\": {");
        for (size_t j = 0; j < d.stateDeltaJson.size(); ++j) {
            std::fprintf(f, "%s \"%s\": %s", (j > 0) ? "," : "",
                         JsonEscape(d.stateDeltaJson[j].first).c_str(),
                         d.stateDeltaJson[j].second.c_str());
        }
        std::fprintf(f, " },\n");

        std::fprintf(f, "      \"textures\": [");
        for (size_t t = 0; t < d.textures.size(); ++t) {
            const DissectTextureEntry& te = d.textures[t];
            std::fprintf(
                f,
                "%s { \"stage\": %d, \"handle\": \"0x%08x\", \"width\": %u, \"height\": %u, \"format\": \"%s\", \"name\": null }",
                (t > 0) ? "," : "", te.stage,
                static_cast<unsigned int>(reinterpret_cast<uintptr_t>(te.handle)), te.width,
                te.height, JsonEscape(te.format).c_str());
        }
        std::fprintf(f, " ],\n");

        std::fprintf(f, "      \"transforms\": { \"world\": ");
        if (d.transforms.world >= 0) std::fprintf(f, "%d", d.transforms.world);
        else std::fprintf(f, "null");
        std::fprintf(f, ", \"view\": ");
        if (d.transforms.view >= 0) std::fprintf(f, "%d", d.transforms.view);
        else std::fprintf(f, "null");
        std::fprintf(f, ", \"projection\": ");
        if (d.transforms.projection >= 0) std::fprintf(f, "%d", d.transforms.projection);
        else std::fprintf(f, "null");
        std::fprintf(f, " },\n");

        std::fprintf(f, "      \"viewport\": [%d, %d, %d, %d, ", d.viewport.x, d.viewport.y,
                     d.viewport.w, d.viewport.h);
        writeFloat(d.viewport.minZ);
        std::fprintf(f, ", ");
        writeFloat(d.viewport.maxZ);
        std::fprintf(f, "],\n");

        std::fprintf(f, "      \"stack\": ");
        writeStackArray(d.stackAddrs, "      ");
        std::fprintf(f, ",\n");

        std::fprintf(f, "      \"thumb\": \"%s\",\n", JsonEscape(d.thumbRel).c_str());
        std::fprintf(f, "      \"mask\": \"%s\",\n", JsonEscape(d.maskRel).c_str());
        std::fprintf(f, "      \"changedPixels\": %llu,\n",
                     static_cast<unsigned long long>(d.changedPixels));
        if (d.hasBbox) {
            std::fprintf(f, "      \"bbox\": [%.4f, %.4f, %.4f, %.4f]\n", d.bbox[0], d.bbox[1],
                         d.bbox[2], d.bbox[3]);
        } else {
            std::fprintf(f, "      \"bbox\": null\n");
        }
        std::fprintf(f, "    }%s\n", (i + 1 < g_DissectDraws.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    std::fprintf(f, "  \"events\": [\n");
    for (size_t i = 0; i < g_DissectEvents.size(); ++i) {
        const DissectEventRecord& ev = g_DissectEvents[i];
        std::fprintf(f, "    { \"afterDraw\": %d, \"type\": \"%s\"", ev.afterDraw,
                     JsonEscape(ev.type).c_str());
        if (ev.type == "clear") {
            std::fprintf(f, ", \"flags\": \"%s\", \"color\": \"%s\", \"z\": ",
                         JsonEscape(ev.flagsStr).c_str(), JsonEscape(ev.colorHex).c_str());
            writeFloat(ev.z);
            std::fprintf(f, ", \"stack\": ");
            writeStackArray(ev.stackAddrs, "    ");
        } else if (ev.type == "viewport") {
            std::fprintf(f, ", \"value\": [%d, %d, %d, %d, ", ev.viewport.x, ev.viewport.y,
                         ev.viewport.w, ev.viewport.h);
            writeFloat(ev.viewport.minZ);
            std::fprintf(f, ", ");
            writeFloat(ev.viewport.maxZ);
            std::fprintf(f, "]");
        } else if (ev.type == "render_target") {
            std::fprintf(f, ", \"value\": \"%s\"", JsonEscape(ev.renderTargetStr).c_str());
        }
        std::fprintf(f, " }%s\n", (i + 1 < g_DissectEvents.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    std::fprintf(f, "  \"matrices\": [\n");
    for (size_t i = 0; i < g_DissectMatrices.size(); ++i) {
        std::fprintf(f, "    [");
        for (int k = 0; k < 16; ++k) {
            if (k > 0) std::fprintf(f, ",");
            writeFloat(g_DissectMatrices[i][k]);
        }
        std::fprintf(f, "]%s\n", (i + 1 < g_DissectMatrices.size()) ? "," : "");
    }
    std::fprintf(f, "  ]\n");
    std::fprintf(f, "}\n");
    std::fclose(f);
}

}  // namespace

bool g_DissectArmed = false;
bool g_DissectActive = false;
bool g_DissectCompletedThisStep = false;
int g_DissectStepOrder = -1;
std::string g_DissectBundleDir;
std::string g_DissectTmpDir;
uint32_t g_DissectThumbW = 384;
uint32_t g_DissectThumbH = 216;
int g_DissectThumbQuality = 60;
bool g_DissectAssemblyVideo = true;
// frame_dissect annotate = true: final_annotated.png, the markers and annotations drawn into the
// dissected frame. stage_overlays = true: overlays/sNN.jpg, the final picture with the pixels each
// stage changed kept bright and outlined and the rest darkened, the stage named in a band.
bool g_DissectAnnotate = false;
bool g_DissectStageOverlays = false;
uint32_t g_DissectVideoW = 960;
uint32_t g_DissectVideoH = 540;
uint32_t g_DissectVideoFps = 30;
uint32_t g_DissectVideoBitrate = 1000000;
int g_DissectFrameIndex = 0;

uint32_t g_DissectWidth = 0;
uint32_t g_DissectHeight = 0;
uint32_t g_DissectPfId = 0;
std::vector<uint8_t> g_DissectPrevBgra;

DissectStateShadow g_DissectBeginState;
DissectStateShadow g_DissectCurState;
DissectViewport g_DissectCurViewport;
void* g_DissectCurRenderTarget = nullptr;

std::vector<DissectDrawRecord> g_DissectDraws;
std::vector<DissectEventRecord> g_DissectEvents;
std::unordered_map<void*, DissectTexMeta> g_DissectTexCache;
IWICImagingFactory* g_DissectWicFactory = nullptr;

void CaptureFilteredStack(std::vector<uintptr_t>& outFrames) {
    outFrames.clear();
    void* raw[32] = {};
    const USHORT count = CaptureStackBackTrace(0, 32, raw, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        const uintptr_t addr = reinterpret_cast<uintptr_t>(raw[i]);
        if (addr == 0) break;
        if (IsIgnoredStackAddr(addr)) continue;
        outFrames.push_back(addr);
        if (outFrames.size() >= 12) break;
    }
}

std::string NormalizeScenarioRelPath(const std::string& raw) {
    const std::string norm = NormalizeSlashes(raw);
    const std::string low = ToLower(norm);
    size_t pos = low.find("/tools/");
    if (pos != std::string::npos) {
        return norm.substr(pos + 1);
    }
    if (low.rfind("tools/", 0) == 0) {
        return norm;
    }
    const size_t slash = norm.find_last_of('/');
    return (slash == std::string::npos) ? norm : norm.substr(slash + 1);
}

unsigned int PrimCountFromVerts(unsigned long prim, unsigned int count) {
    switch (prim) {
    case 1: return count;
    case 2: return static_cast<unsigned int>(static_cast<int>(count) / 2);
    case 3: return (count > 0) ? (count - 1) : 0;
    case 4: return static_cast<unsigned int>(static_cast<int>(count) / 3);
    case 5:
    case 6: return (count >= 2) ? (count - 2) : 0;
    default: return 0;
    }
}

void RefreshDissectTransforms(void* pipeline) {
    if (g_OrigGetWorld) {
        RpTransform12 w{};
        if (g_OrigGetWorld(pipeline, &w) >= 0) {
            g_DissectWorldMat = TransformToMat16(w);
        }
    }
    if (g_OrigGetView) {
        RpTransform12 v{};
        if (g_OrigGetView(pipeline, &v) >= 0) {
            g_DissectViewMat = TransformToMat16(v);
        }
    }
    if (g_OrigGetProjection) {
        float p[16] = {};
        if (g_OrigGetProjection(pipeline, p) >= 0) {
            for (int i = 0; i < 16; ++i) {
                g_DissectProjMat[i] = (!std::isfinite(p[i]) || p[i] == 0.0f) ? 0.0f : p[i];
            }
        }
    }
}

void ReadShadowFromPipeline(void* pipeline, DissectStateShadow& out) {
    out.renderStates.clear();
    if (g_OrigGetRenderState) {
        for (unsigned int rs : kTrackedRenderStateIds) {
            int val = 0;
            if (g_OrigGetRenderState(pipeline, rs, &val) >= 0) {
                out.renderStates[rs] = val;
            }
        }
    }
    std::memset(out.tssValid, 0, sizeof(out.tssValid));
    std::memset(out.tssValues, 0, sizeof(out.tssValues));
    if (g_OrigGetTextureStageState) {
        for (int s = 0; s < 8; ++s) {
            for (int t : kTrackedTssIds) {
                int val = 0;
                if (g_OrigGetTextureStageState(pipeline, s, t, &val) >= 0) {
                    out.tssValid[s][t] = true;
                    out.tssValues[s][t] = val;
                }
            }
        }
    }
    std::memset(out.boundTextures, 0, sizeof(out.boundTextures));
    if (g_OrigGetTextureStageTexture) {
        for (int s = 0; s < 8; ++s) {
            void* h = nullptr;
            if (g_OrigGetTextureStageTexture(pipeline, s, &h) >= 0) {
                out.boundTextures[s] = h;
            }
        }
    }
}

DissectViewport ReadViewportFromPipeline(void* pipeline) {
    DissectViewport vp;
    if (g_OrigGetViewportRect) {
        g_OrigGetViewportRect(pipeline, &vp.x, &vp.y, &vp.w, &vp.h);
    }
    if (g_OrigGetDepthRange) {
        g_OrigGetDepthRange(pipeline, &vp.minZ, &vp.maxZ);
    }
    return vp;
}

IWICImagingFactory* EnsureDissectWicFactory() {
    if (!g_DissectWicFactory) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&g_DissectWicFactory));
    }
    return g_DissectWicFactory;
}

HRESULT SaveBgraPngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                           uint32_t height, uint8_t* bgraData, bool adaptiveFilter) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    hr = encoder->CreateNewFrame(&frame, &propBag);
    if (FAILED(hr)) return hr;

    if (adaptiveFilter && propBag) {
        PROPBAG2 opt = {};
        opt.pstrName = const_cast<LPOLESTR>(L"FilterOption");
        VARIANT var = {};
        var.vt = VT_UI1;
        var.bVal = WICPngFilterAdaptive;
        propBag->Write(1, &opt, &var);
    }
    hr = frame->Initialize(propBag.ptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 4;
    hr = frame->WritePixels(height, stride, stride * height, bgraData);
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

HRESULT SaveBgraJpegWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, const uint8_t* bgraData, std::vector<uint8_t>& bgrScratch,
                            int qualityPct) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    const size_t pxCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    bgrScratch.resize(pxCount * 3);
    for (size_t i = 0; i < pxCount; ++i) {
        bgrScratch[i * 3 + 0] = bgraData[i * 4 + 0];
        bgrScratch[i * 3 + 1] = bgraData[i * 4 + 1];
        bgrScratch[i * 3 + 2] = bgraData[i * 4 + 2];
    }

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    hr = encoder->CreateNewFrame(&frame, &propBag);
    if (FAILED(hr)) return hr;

    if (propBag) {
        PROPBAG2 opt = {};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT var = {};
        var.vt = VT_R4;
        var.fltVal = static_cast<float>((std::max)(10, (std::min)(100, qualityPct))) / 100.0f;
        propBag->Write(1, &opt, &var);
    }
    hr = frame->Initialize(propBag.ptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat24bppBGR;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 3;
    hr = frame->WritePixels(height, stride, stride * height, bgrScratch.data());
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

bool LockBackBufferToBgra(void* pipeline, uint32_t& outW, uint32_t& outH, uint32_t& outPfId,
                          std::vector<uint8_t>& outBgra, Genresult* outGr) {
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        if (outGr) *outGr = -1;
        return false;
    }
    RpLockData lock = {};
    const Genresult gr = g_OrigLockBuffer(pipeline, &lock);
    if (outGr) *outGr = gr;
    if (gr != kGrOk) {
        return false;
    }
    CaptureStats dummy{};
    const bool ok = CopyLockDataToBgra(lock, outBgra, false, &dummy);
    g_OrigUnlockBuffer(pipeline);
    if (!ok || lock.width == 0 || lock.height == 0) {
        return false;
    }
    outW = lock.width;
    outH = lock.height;
    outPfId = lock.pfId;
    return true;
}

void RecordDissectDraw(void* pipeline, const char* apiName, unsigned long prim, unsigned int fvf,
                       bool hasFvf, bool hasVertCount, unsigned int vertCount, bool hasIdxCount,
                       unsigned int idxCount, unsigned int primCount) {
    DissectDrawRecord rec;
    rec.n = static_cast<int>(g_DissectDraws.size()) + 1;
    rec.api = apiName;
    rec.prim = prim;
    const char* pName = PrimTypeName(prim);
    if (pName) {
        rec.primName = pName;
    } else {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lu", prim);
        rec.primName = buf;
    }
    rec.primCount = primCount;
    rec.hasVertexCount = hasVertCount;
    rec.vertexCount = vertCount;
    rec.hasIndexCount = hasIdxCount;
    rec.indexCount = idxCount;
    rec.hasFvf = hasFvf;
    rec.fvf = fvf;

    auto readRs = [&](unsigned int id, int fallback) -> int {
        auto it = g_DissectCurState.renderStates.find(id);
        return (it != g_DissectCurState.renderStates.end()) ? it->second : fallback;
    };
    rec.rsZEnable = readRs(7, 1);
    rec.rsZWriteEnable = readRs(14, 1);
    rec.rsAlphaBlendEnable = readRs(27, 0);
    rec.rsSrcBlend = readRs(19, 2);
    rec.rsDestBlend = readRs(20, 1);
    rec.rsCullMode = readRs(22, 1);
    rec.rsFillMode = readRs(8, 3);
    rec.rsLighting = readRs(137, 0);
    rec.rsFogEnable = readRs(28, 0);
    rec.rsAlphaTestEnable = readRs(15, 0);

    const DissectStateShadow& cmpState =
        g_DissectHasPrevDrawState ? g_DissectPrevDrawState : g_DissectBeginState;
    for (const auto& kv : g_DissectCurState.renderStates) {
        auto itOld = cmpState.renderStates.find(kv.first);
        if (itOld == cmpState.renderStates.end() || itOld->second != kv.second) {
            const char* rsName = RenderStateName(kv.first);
            std::string key;
            if (rsName) {
                key = rsName;
            } else {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "RS_%u", kv.first);
                key = buf;
            }
            rec.stateDeltaJson.emplace_back(key, FormatRenderStateJsonValue(kv.first, kv.second));
        }
    }
    for (int s = 0; s < 8; ++s) {
        for (int t : kTrackedTssIds) {
            if (!g_DissectCurState.tssValid[s][t]) continue;
            const int curVal = g_DissectCurState.tssValues[s][t];
            if (!cmpState.tssValid[s][t] || cmpState.tssValues[s][t] != curVal) {
                rec.stateDeltaJson.emplace_back(TextureStageKeyName(s, t),
                                                FormatTssJsonValue(t, curVal));
            }
        }
    }
    g_DissectPrevDrawState = g_DissectCurState;
    g_DissectHasPrevDrawState = true;

    for (int s = 0; s < 8; ++s) {
        void* tex = g_DissectCurState.boundTextures[s];
        if (!tex) continue;
        auto it = g_DissectTexCache.find(tex);
        if (it == g_DissectTexCache.end()) {
            DissectTexMeta meta;
            int levels = 0;
            int pf = 0;
            if (g_OrigGetTextureDim &&
                g_OrigGetTextureDim(pipeline, tex, &meta.width, &meta.height, &levels) >= 0) {
                if (g_OrigGetTextureFormat && g_OrigGetTextureFormat(pipeline, tex, &pf) >= 0) {
                    const char* pfName = PixelFormatName(pf);
                    if (pfName) {
                        meta.format = pfName;
                    } else {
                        char fbuf[32];
                        std::snprintf(fbuf, sizeof(fbuf), "PF_%d", pf);
                        meta.format = fbuf;
                    }
                } else {
                    meta.format = "UNKNOWN";
                }
                meta.valid = true;
            }
            it = g_DissectTexCache.emplace(tex, meta).first;
        }
        DissectTextureEntry te;
        te.stage = s;
        te.handle = tex;
        te.width = it->second.width;
        te.height = it->second.height;
        te.format = it->second.valid ? it->second.format : "UNKNOWN";
        rec.textures.push_back(te);
    }

    RefreshDissectTransforms(pipeline);
    rec.transforms.world = g_EverSetWorld ? InternDissectMatrix(g_DissectWorldMat) : -1;
    rec.transforms.view = g_EverSetView ? InternDissectMatrix(g_DissectViewMat) : -1;
    rec.transforms.projection = g_EverSetProjection ? InternDissectMatrix(g_DissectProjMat) : -1;
    rec.viewport = g_DissectCurViewport;
    rec.renderTarget = g_DissectCurRenderTarget;

    CaptureFilteredStack(rec.stackAddrs);

    const int eventsSinceLast = static_cast<int>(g_DissectEvents.size()) - g_DissectLastEventCountAtDraw;
    g_DissectLastEventCountAtDraw = static_cast<int>(g_DissectEvents.size());
    if (!g_DissectDraws.empty()) {
        if (ShouldSavePrevCandidate(g_DissectDraws.back(), rec, eventsSinceLast)) {
            SaveCandidateStageJpgIfNeeded(g_DissectDraws.back().n);
        }
    }

    char thumbRel[64];
    char maskRel[64];
    std::snprintf(thumbRel, sizeof(thumbRel), "thumbs/d%04d.jpg", rec.n);
    std::snprintf(maskRel, sizeof(maskRel), "masks/d%04d.png", rec.n);
    rec.thumbRel = thumbRel;
    rec.maskRel = maskRel;

    if (g_DissectCurRenderTarget == nullptr) {
        uint32_t w = 0, h = 0, pfId = 0;
        Genresult lgr = 0;
        if (LockBackBufferToBgra(pipeline, w, h, pfId, g_DissectCurrBgra, &lgr) &&
            w == g_DissectWidth && h == g_DissectHeight) {
            ComputeDiffAndMask(g_DissectPrevBgra.data(), g_DissectCurrBgra.data(), w, h,
                               g_DissectThumbW, g_DissectThumbH, rec.changedPixels, rec.hasBbox,
                               rec.bbox, g_DissectDiffBits, g_DissectMaskGray);
            g_DissectThumbBgra.resize(static_cast<size_t>(g_DissectThumbW) * g_DissectThumbH * 4);
            DownscaleBgraBilinear(g_DissectCurrBgra.data(), w, h, g_DissectThumbBgra.data(),
                                  g_DissectThumbW, g_DissectThumbH);

            IWICImagingFactory* factory = EnsureDissectWicFactory();
            SaveBgraJpegWicFast(factory, JoinPath(g_DissectBundleDir, rec.thumbRel),
                                g_DissectThumbW, g_DissectThumbH, g_DissectThumbBgra.data(),
                                g_DissectBgrScratch, g_DissectThumbQuality);
            SaveGray8PngWicFast(factory, JoinPath(g_DissectBundleDir, rec.maskRel), g_DissectThumbW,
                                g_DissectThumbH, g_DissectMaskGray.data());

            g_DissectPrevBgra.swap(g_DissectCurrBgra);
        } else {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"frame_dissect_lock_error\",\"draw\":%d,\"gr\":%ld",
                          rec.n, lgr);
            WriteLogLine(msg);
        }
    }

    g_DissectDraws.push_back(std::move(rec));
}

void RemoveDirectoryTree(const std::string& dirPath) {
    WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA(JoinPath(dirPath, "*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (std::strcmp(fd.cFileName, ".") == 0 || std::strcmp(fd.cFileName, "..") == 0) {
                continue;
            }
            const std::string child = JoinPath(dirPath, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryTree(child);
            } else {
                DeleteFileA(child.c_str());
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dirPath.c_str());
}

void FinalizeFrameDissect() {
    const ULONGLONG tStart = GetTickCount64();
    const int nDraws = static_cast<int>(g_DissectDraws.size());

    // Save final.png and ensure last draw has a candidate JPEG.
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    const std::string finalPngPath = JoinPath(g_DissectBundleDir, "final.png");
    SaveBgraPngWicFast(factory, finalPngPath, g_DissectWidth, g_DissectHeight,
                       g_DissectPrevBgra.data(), true);
    SaveCandidateStageJpgIfNeeded(nDraws);

    ResolveAllDissectSymbols();
    const std::vector<DissectStageRecord> stages = BuildDissectStages();

    // Promote each stage's lastDraw temp JPEG to stages/sNN.jpg.
    EnsureParentDirectories(JoinPath(g_DissectBundleDir, "stages\\placeholder"));
    uint64_t stagesBytes = 0;
    for (const DissectStageRecord& st : stages) {
        char tmpLeaf[64];
        std::snprintf(tmpLeaf, sizeof(tmpLeaf), "d%04d.jpg", st.lastDraw);
        const std::string srcTmp = JoinPath(g_DissectTmpDir, tmpLeaf);
        const std::string dstStage = JoinPath(g_DissectBundleDir, st.imageRel);
        if (!CopyFileA(srcTmp.c_str(), dstStage.c_str(), FALSE)) {
            SaveBgraJpegWicFast(factory, dstStage, g_DissectWidth, g_DissectHeight,
                                g_DissectPrevBgra.data(), g_DissectBgrScratch,
                                kDissectStageJpegQuality);
        }
        stagesBytes += GetFileSizeBytes(dstStage);
    }
    RemoveDirectoryTree(g_DissectTmpDir);
    WriteDissectExtras(stages);

    uint64_t thumbsBytes = 0;
    uint64_t masksBytes = 0;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        thumbsBytes += GetFileSizeBytes(JoinPath(g_DissectBundleDir, d.thumbRel));
        masksBytes += GetFileSizeBytes(JoinPath(g_DissectBundleDir, d.maskRel));
    }
    const uint64_t finalBytes = GetFileSizeBytes(finalPngPath);

    const std::string jsonPath = JoinPath(g_DissectBundleDir, "frame.json");
    WriteDissectFrameJson(jsonPath, stages, false);
    const uint64_t jsonBytesEst = GetFileSizeBytes(jsonPath);

    bool hasVideo = false;
    uint64_t videoBytes = 0;
    if (g_DissectAssemblyVideo) {
        const uint64_t nonVideoBytes = finalBytes + stagesBytes + thumbsBytes + masksBytes + jsonBytesEst;
        const uint64_t targetTotal = 5500000ULL;
        const uint64_t availForVideo =
            (nonVideoBytes + 450000ULL < targetTotal) ? (targetTotal - nonVideoBytes) : 650000ULL;
        uint32_t dynBitrate = static_cast<uint32_t>((availForVideo * 8ULL) / 10ULL);
        dynBitrate = (std::max)(400000u, (std::min)(g_DissectVideoBitrate, dynBitrate));

        const std::string videoPath = JoinPath(g_DissectBundleDir, "assembly.mp4");
        hasVideo = GenerateAssemblyMp4(videoPath, stages, g_DissectVideoW, g_DissectVideoH,
                                       g_DissectVideoFps, dynBitrate);
        if (hasVideo) {
            videoBytes = GetFileSizeBytes(videoPath);
            WriteDissectFrameJson(jsonPath, stages, true);
        }
    }
    const uint64_t jsonBytes = GetFileSizeBytes(jsonPath);
    const uint64_t totalBytes =
        finalBytes + stagesBytes + thumbsBytes + masksBytes + videoBytes + jsonBytes;

    size_t totalFrames = 0;
    size_t resolvedFuncs = 0;
    size_t resolvedLines = 0;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        for (uintptr_t a : d.stackAddrs) {
            ++totalFrames;
            const auto it = g_DissectSymCache.find(a);
            if (it != g_DissectSymCache.end()) {
                if (it->second.hasFunction) ++resolvedFuncs;
                if (it->second.hasLine) ++resolvedLines;
            }
        }
    }

    const ULONGLONG elapsedMs = GetTickCount64() - tStart;
    char logMsg[768];
    std::snprintf(
        logMsg, sizeof(logMsg),
        "\"event\":\"frame_dissect\",\"step\":%d,\"ok\":true,\"frame\":%d,\"width\":%u,\"height\":%u,\"thumb_width\":%u,\"thumb_height\":%u,\"draw_count\":%u,\"stage_count\":%u,\"event_count\":%u,\"matrix_count\":%u,\"stack_frames\":%u,\"resolved_funcs\":%u,\"resolved_lines\":%u,\"unique_addrs\":%u,\"final_bytes\":%llu,\"stages_bytes\":%llu,\"thumbs_bytes\":%llu,\"masks_bytes\":%llu,\"video_bytes\":%llu,\"json_bytes\":%llu,\"total_bytes\":%llu,\"elapsed_ms\":%llu",
        g_DissectStepOrder, g_DissectFrameIndex, g_DissectWidth, g_DissectHeight, g_DissectThumbW,
        g_DissectThumbH, static_cast<unsigned int>(g_DissectDraws.size()),
        static_cast<unsigned int>(stages.size()),
        static_cast<unsigned int>(g_DissectEvents.size()),
        static_cast<unsigned int>(g_DissectMatrices.size()),
        static_cast<unsigned int>(totalFrames), static_cast<unsigned int>(resolvedFuncs),
        static_cast<unsigned int>(resolvedLines),
        static_cast<unsigned int>(g_DissectSymCache.size()),
        static_cast<unsigned long long>(finalBytes),
        static_cast<unsigned long long>(stagesBytes),
        static_cast<unsigned long long>(thumbsBytes),
        static_cast<unsigned long long>(masksBytes),
        static_cast<unsigned long long>(videoBytes),
        static_cast<unsigned long long>(jsonBytes),
        static_cast<unsigned long long>(totalBytes),
        static_cast<unsigned long long>(elapsedMs));
    WriteLogLine(logMsg);
}

void ResetDissectFrameState() {
    g_DissectDraws.clear();
    g_DissectEvents.clear();
    g_DissectMatrices.clear();
    g_DissectSymCache.clear();
    g_DissectTmpSaved.clear();
    g_DissectHasPrevDrawState = false;
    g_DissectLastEventCountAtDraw = 0;
}

}  // namespace probe
