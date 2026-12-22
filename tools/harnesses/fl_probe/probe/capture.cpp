// capture.cpp -- Back-buffer conversion, PNG screenshots and MP4 video capture.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Back-buffer BGRA conversion, WIC PNG capture, & Media Foundation MP4 capture
// ---------------------------------------------------------------------------
//
// A capture locks the back buffer before the present, so it needs a lockable back buffer
// (LOCKABLE_BACKBUFFER, set by the runner) and is not covered by other windows. The alpha of the
// pictures is opaque. Video frames are scaled down bilinearly and taken at video_fps of real time,
// or of game time with clock = frames; a slow game gives fewer frames, not a faster clip.

namespace {

CaptureQueue g_EncoderQueue;

bool g_VideoRecording = false;

// Only defer stills during a recording. Save failures propagate at video_stop.
HRESULT SaveCapturePng(const std::string& path, uint32_t width, uint32_t height,
                       std::vector<uint8_t>& pixels) {
    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording) {
        LeaveCriticalSection(&g_VideoLock);
        return SaveBgraPngWic(path, width, height, pixels.data());
    }
    g_PngQueue.Submit([path, width, height, image = std::move(pixels)]() mutable {
        return SaveBgraPngWic(path, width, height, image.data());
    });
    LeaveCriticalSection(&g_VideoLock);
    return S_OK;
}

IMFSinkWriter* g_VideoWriter = nullptr;

DWORD g_VideoStreamIndex = 0;

std::string g_VideoPath;

uint32_t g_VideoWidth = 960;

uint32_t g_VideoHeight = 540;

uint32_t g_VideoFps = 30;

uint32_t g_VideoBitrate = 2500000;

int g_VideoFramesWritten = 0;

int g_VideoSubmitted = 0;

int g_VideoFirstFrame = 0;

bool g_VideoReadFailed = false;

LARGE_INTEGER g_QpcFreq = {};

LARGE_INTEGER g_VideoStartQpc = {};

LONGLONG g_VideoNextTarget100ns = 0;

LONGLONG g_VideoLastSampleTime100ns = -1;

std::vector<uint8_t> g_VideoDstBgra;

// Recording as PNG frames in <stem>_frames\: the state of a started capture without a writer.
bool StartFrameSequence(const std::string& resolvedPath, uint32_t width, uint32_t height, uint32_t fps,
                        int stepOrder, long encoderHr) {
    g_VideoFramesDir = PathWithoutExtension(resolvedPath) + "_frames";
    EnsureParentDirectories(g_VideoFramesDir + "\\frame_0000.png");
    // The frames of an earlier run go first.
    WIN32_FIND_DATAA fd = {};
    HANDLE find = FindFirstFileA((g_VideoFramesDir + "\\frame_*.png").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            DeleteFileA((g_VideoFramesDir + "\\" + fd.cFileName).c_str());
        } while (FindNextFileA(find, &fd));
        FindClose(find);
    }
    QueryPerformanceFrequency(&g_QpcFreq);
    QueryPerformanceCounter(&g_VideoStartQpc);
    g_VideoFrames = true;
    g_VideoPath = resolvedPath;
    g_VideoWidth = width;
    g_VideoHeight = height;
    g_VideoFps = fps;
    g_VideoFramesWritten = 0;
    g_VideoNextTarget100ns = 0;
    g_VideoLastSampleTime100ns = -1;
    g_VideoDstBgra.resize(static_cast<size_t>(width) * height * 4);
    g_VideoFirstFrame = g_TotalFrames;
    g_VideoSubmitted = 0;
    g_VideoReadFailed = false;
    g_VideoRecording = true;
    char msg[1024];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"video_start\",\"step\":%d,\"path\":\"%s\",\"ok\":true,\"format\":\"frames\","
                  "\"encoder_hr\":%ld,\"width\":%u,\"height\":%u,\"fps\":%u",
                  stepOrder, JsonEscape(g_VideoFramesDir).c_str(), encoderHr, width, height, fps);
    WriteLogLine(msg);
    return true;
}

// The worker sees only detached pixels. Game objects and the D3D device
// remain on the game thread, and the writer stays alive until Finish().
HRESULT EncodeVideoFrame(const std::vector<uint8_t>& pixels, uint32_t width, uint32_t height,
                         LONGLONG elapsed100ns, LONGLONG frameDur100ns) {
    g_VideoDstBgra.resize(static_cast<size_t>(g_VideoWidth) * g_VideoHeight * 4);
    DownscaleBgraBilinear(pixels.data(), width, height, g_VideoDstBgra.data(),
                          g_VideoWidth, g_VideoHeight);
    if (g_VideoSheet && g_VideoSheetFrames.size() < 1800) {
        const uint32_t tw = (std::min)(g_VideoWidth, 400u);
        const uint32_t th = tw * g_VideoHeight / g_VideoWidth;
        std::vector<uint8_t> thumb(static_cast<size_t>(tw) * th * 4);
        DownscaleBgraBilinear(g_VideoDstBgra.data(), g_VideoWidth, g_VideoHeight, thumb.data(), tw, th);
        g_VideoSheetFrames.push_back(std::move(thumb));
        g_VideoSheetTimes.push_back(static_cast<double>(elapsed100ns) / 10000000.0);
    }
    if (g_VideoFrames) {
        char name[32];
        std::snprintf(name, sizeof(name), "\\frame_%04d.png", g_VideoFramesWritten);
        HRESULT hr = SaveBgraPngWic(g_VideoFramesDir + name, g_VideoWidth, g_VideoHeight, g_VideoDstBgra.data());
        if (SUCCEEDED(hr)) ++g_VideoFramesWritten;
        return hr;
    }

    const DWORD dstStride = g_VideoWidth * 4;
    const DWORD dstBytes = dstStride * g_VideoHeight;
    IMFMediaBuffer* buf = nullptr;
    HRESULT hr = MFCreateMemoryBuffer(dstBytes, &buf);
    if (SUCCEEDED(hr) && buf) {
        BYTE* dstPtr = nullptr;
        hr = buf->Lock(&dstPtr, nullptr, nullptr);
        if (SUCCEEDED(hr) && dstPtr) {
            hr = MFCopyImage(dstPtr, static_cast<LONG>(dstStride), g_VideoDstBgra.data(),
                        static_cast<LONG>(dstStride), dstStride, g_VideoHeight);
            buf->Unlock();
            if (SUCCEEDED(hr)) hr = buf->SetCurrentLength(dstBytes);
        }
        IMFSample* sample = nullptr;
        if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
        if (SUCCEEDED(hr) && sample) {
            const LONGLONG sampleTime =
                (g_VideoFramesWritten == 0)
                    ? 0LL
                    : (std::max)(g_VideoLastSampleTime100ns + 10000LL, elapsed100ns);
            hr = sample->AddBuffer(buf);
            if (SUCCEEDED(hr)) hr = sample->SetSampleTime(sampleTime);
            if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(frameDur100ns);
            if (SUCCEEDED(hr)) hr = g_VideoWriter->WriteSample(g_VideoStreamIndex, sample);
            if (SUCCEEDED(hr)) {
                g_VideoLastSampleTime100ns = sampleTime;
                ++g_VideoFramesWritten;
            }
            sample->Release();
        }
        buf->Release();
    }
    return hr;
}

}  // namespace

// video_start progress = <seconds>: the planned length of the clip (0: no progress bar).
double g_VideoProgressLength = 0.0;

bool CopyLockDataToBgra(const RpLockData& lock, std::vector<uint8_t>& bgra, bool computeStats,
                        CaptureStats* outStats) {
    if (!lock.bits || lock.width == 0 || lock.height == 0) {
        return false;
    }
    const uint32_t w = lock.width;
    const uint32_t h = lock.height;
    bgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    uint64_t nonBlack = 0;
    uint64_t lumaSum = 0;

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srcRow = lock.bits + static_cast<size_t>(y) * lock.pitch;
        uint8_t* dstRow = bgra.data() + static_cast<size_t>(y) * w * 4;

        if (lock.pfId == 7 || lock.pfId == 8) {
            if (!computeStats) {
                std::memcpy(dstRow, srcRow, static_cast<size_t>(w) * 4);
                for (uint32_t x = 0; x < w; ++x) {
                    dstRow[x * 4 + 3] = 0xFF;
                }
            } else {
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t b = srcRow[x * 4 + 0];
                    const uint8_t g = srcRow[x * 4 + 1];
                    const uint8_t r = srcRow[x * 4 + 2];
                    dstRow[x * 4 + 0] = b;
                    dstRow[x * 4 + 1] = g;
                    dstRow[x * 4 + 2] = r;
                    dstRow[x * 4 + 3] = 0xFF;
                    if (r > 4 || g > 4 || b > 4) {
                        ++nonBlack;
                    }
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 2) {
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t b = srcRow[x * 3 + 0];
                const uint8_t g = srcRow[x * 3 + 1];
                const uint8_t r = srcRow[x * 3 + 2];
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 3) {
            const auto* px = reinterpret_cast<const uint16_t*>(srcRow);
            for (uint32_t x = 0; x < w; ++x) {
                const uint16_t v = px[x];
                const uint8_t r = static_cast<uint8_t>(((v >> 11) & 0x1F) * 255 / 31);
                const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x3F) * 255 / 63);
                const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 4 || lock.pfId == 6) {
            const auto* px = reinterpret_cast<const uint16_t*>(srcRow);
            for (uint32_t x = 0; x < w; ++x) {
                const uint16_t v = px[x];
                const uint8_t r = static_cast<uint8_t>(((v >> 10) & 0x1F) * 255 / 31);
                const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x1F) * 255 / 31);
                const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else {
            return false;
        }
    }

    if (outStats) {
        outStats->width = w;
        outStats->height = h;
        outStats->pfId = lock.pfId;
        outStats->totalPixels = static_cast<uint64_t>(w) * static_cast<uint64_t>(h);
        if (computeStats) {
            outStats->nonBlackPixels = nonBlack;
            outStats->meanLuma = outStats->totalPixels > 0
                                     ? static_cast<double>(lumaSum) /
                                           static_cast<double>(outStats->totalPixels)
                                     : 0.0;
        }
    }
    return true;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) {
        return std::wstring();
    }
    const int wlen = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    if (wlen <= 0) {
        return std::wstring();
    }
    std::wstring out(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &out[0], wlen);
    if (!out.empty() && out.back() == L'\0') {
        out.pop_back();
    }
    return out;
}

HRESULT SaveBgraPngWic(const std::string& outPath, uint32_t width, uint32_t height, uint8_t* bgraData) {
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) {
        return E_FAIL;
    }

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return hr;

    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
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

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 4;
    const UINT bufSize = stride * height;
    hr = frame->WritePixels(height, stride, bufSize, bgraData);
    if (FAILED(hr)) return hr;

    hr = frame->Commit();
    if (FAILED(hr)) return hr;

    return encoder->Commit();
}

CaptureQueue g_PngQueue;
CRITICAL_SECTION g_VideoLock;

CaptureStats CaptureScreenshot(void* pipeline, const std::string& resolvedPath, int annotate) {
    CaptureStats stats;
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        stats.lockResult = -1;
        return stats;
    }

    RpLockData lock = {};
    const Genresult lr = g_OrigLockBuffer(pipeline, &lock);
    stats.lockResult = lr;
    if (lr != kGrOk) {
        return stats;
    }

    std::vector<uint8_t> bgra;
    const bool converted = CopyLockDataToBgra(lock, bgra, true, &stats);
    g_OrigUnlockBuffer(pipeline);

    if (!converted) {
        stats.wicHr = E_INVALIDARG;
        return stats;
    }
    if (annotate == 4) {
        // A single panel for a comparison, without duplicate plain and captioned stills.
        ComposeAnnotationsInto(bgra.data(), stats.width, stats.height, true, 1);
        ComposeOverlayInto(bgra.data(), stats.width, stats.height);
        stats.wicHr = SaveCapturePng(resolvedPath, stats.width, stats.height, bgra);
        stats.ok = SUCCEEDED(stats.wicHr);
        return stats;
    }
    if (annotate >= 2) {
        std::vector<uint8_t> plain = bgra;
        ComposeOverlayInto(plain.data(), stats.width, stats.height);
        SaveCapturePng(resolvedPath, stats.width, stats.height, plain);
    }
    if (annotate == 3) {
        // annotate = all: also the markers alone (no title, legend or caption), for the halves of
        // a pair whose texts go into the pair's bands.
        std::vector<uint8_t> markers = bgra;
        ComposeAnnotationsInto(markers.data(), stats.width, stats.height, true);
        ComposeOverlayInto(markers.data(), stats.width, stats.height);
        SaveCapturePng(PathWithoutExtension(resolvedPath) + "_markers.png", stats.width, stats.height, markers);
    }
    uint32_t outWidth = stats.width;
    uint32_t outHeight = stats.height;
    if (annotate != 0 && SceneAnnotationMargin()) {
        // Title above, legend and caption below the game's picture.
        ComposeOverlayInto(bgra.data(), stats.width, stats.height);
        std::vector<uint8_t> framed;
        ComposeMarginPicture(bgra, stats.width, stats.height, framed, outWidth, outHeight);
        bgra.swap(framed);
    } else {
        if (annotate != 0) {
            ComposeAnnotationsInto(bgra.data(), stats.width, stats.height);
        }
        ComposeOverlayInto(bgra.data(), stats.width, stats.height);
    }

    std::string path = resolvedPath;
    if (annotate >= 2) {
        path = PathWithoutExtension(path) + "_annotated.png";
    }
    stats.wicHr = SaveCapturePng(path, outWidth, outHeight, bgra);
    stats.ok = SUCCEEDED(stats.wicHr);
    return stats;
}

std::string ResolveOutputPath(const std::string& rawPath) {
    if (IsAbsolutePath(rawPath)) {
        return rawPath;
    }
    if (!g_OutDir.empty()) {
        return JoinPath(g_OutDir, rawPath);
    }
    return JoinPath(GetExeDir(), rawPath);
}

// Media Foundation H.264 MP4 recording state
bool g_VideoLockInitialized = false;
bool g_MfStarted = false;
bool g_ComInitializedByProbe = false;
bool g_VideoFrameClock = false;

void DownscaleBgraBilinear(const uint8_t* src, uint32_t sw, uint32_t sh, uint8_t* dst, uint32_t dw,
                            uint32_t dh) {
    if (sw == dw && sh == dh) {
        std::memcpy(dst, src, static_cast<size_t>(dw) * dh * 4);
        return;
    }

    std::vector<uint32_t> x0Arr(dw);
    std::vector<uint32_t> x1Arr(dw);
    std::vector<uint32_t> wxArr(dw);
    for (uint32_t x = 0; x < dw; ++x) {
        const double sx = ((static_cast<double>(x) + 0.5) * static_cast<double>(sw) /
                           static_cast<double>(dw)) -
                          0.5;
        const double clamped = (std::max)(0.0, (std::min)(static_cast<double>(sw - 1), sx));
        const uint32_t x0 = static_cast<uint32_t>(clamped);
        const uint32_t x1 = (std::min)(x0 + 1, sw - 1);
        x0Arr[x] = x0;
        x1Arr[x] = x1;
        wxArr[x] = static_cast<uint32_t>((clamped - static_cast<double>(x0)) * 256.0 + 0.5);
    }

    for (uint32_t y = 0; y < dh; ++y) {
        const double sy = ((static_cast<double>(y) + 0.5) * static_cast<double>(sh) /
                           static_cast<double>(dh)) -
                          0.5;
        const double clamped = (std::max)(0.0, (std::min)(static_cast<double>(sh - 1), sy));
        const uint32_t y0 = static_cast<uint32_t>(clamped);
        const uint32_t y1 = (std::min)(y0 + 1, sh - 1);
        const uint32_t wy = static_cast<uint32_t>((clamped - static_cast<double>(y0)) * 256.0 + 0.5);
        const uint32_t iwy = 256u - wy;

        const uint8_t* row0 = src + static_cast<size_t>(y0) * sw * 4;
        const uint8_t* row1 = src + static_cast<size_t>(y1) * sw * 4;
        uint8_t* outRow = dst + static_cast<size_t>(y) * dw * 4;

        for (uint32_t x = 0; x < dw; ++x) {
            const uint32_t x0 = x0Arr[x] * 4;
            const uint32_t x1 = x1Arr[x] * 4;
            const uint32_t wx = wxArr[x];
            const uint32_t iwx = 256u - wx;

            const uint32_t w00 = iwx * iwy;
            const uint32_t w10 = wx * iwy;
            const uint32_t w01 = iwx * wy;
            const uint32_t w11 = wx * wy;

            const uint32_t b = (row0[x0 + 0] * w00 + row0[x1 + 0] * w10 + row1[x0 + 0] * w01 +
                                row1[x1 + 0] * w11 + 32768u) >>
                               16;
            const uint32_t g = (row0[x0 + 1] * w00 + row0[x1 + 1] * w10 + row1[x0 + 1] * w01 +
                                row1[x1 + 1] * w11 + 32768u) >>
                               16;
            const uint32_t r = (row0[x0 + 2] * w00 + row0[x1 + 2] * w10 + row1[x0 + 2] * w01 +
                                row1[x1 + 2] * w11 + 32768u) >>
                               16;

            outRow[x * 4 + 0] = static_cast<uint8_t>(b);
            outRow[x * 4 + 1] = static_cast<uint8_t>(g);
            outRow[x * 4 + 2] = static_cast<uint8_t>(r);
            outRow[x * 4 + 3] = 0xFF;
        }
    }
}

bool StartVideoCapture(const std::string& resolvedPath, uint32_t width, uint32_t height,
                       uint32_t fps, uint32_t bitrate, int stepOrder, bool framesOnly) {
    g_VideoFrames = false;
    g_VideoSheetFrames.clear();
    g_VideoSheetTimes.clear();

    EnterCriticalSection(&g_VideoLock);
    EnsureParentDirectories(resolvedPath);
    const std::wstring wpath = ToWide(resolvedPath);
    if (wpath.empty()) {
        LeaveCriticalSection(&g_VideoLock);
        return false;
    }

    // H.264 requires even dimensions.
    width = (std::max)(64u, width & ~1u);
    height = (std::max)(64u, height & ~1u);
    fps = (std::max)(1u, (std::min)(120u, fps));
    bitrate = (std::max)(100000u, bitrate);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (comHr == S_OK) {
        g_ComInitializedByProbe = true;
    }
    if (framesOnly) {
        const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, 0);
        LeaveCriticalSection(&g_VideoLock);
        return started;
    }

    HRESULT hr = S_OK;
    if (!g_MfStarted) {
        hr = MFStartup(MF_VERSION);
        if (FAILED(hr)) {
            char err[192];
            std::snprintf(err, sizeof(err), "\"event\":\"video_encoder\",\"step\":%d,\"ok\":false,\"hr\":%ld",
                          stepOrder, static_cast<long>(hr));
            WriteLogLine(err);
            const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, static_cast<long>(hr));
            LeaveCriticalSection(&g_VideoLock);
            return started;
        }
        g_MfStarted = true;
    }

    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    if (attr) {
        attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    IMFSinkWriter* writer = nullptr;
    hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attr, &writer);
    if (attr) {
        attr->Release();
    }
    if (FAILED(hr) || !writer) {
        char err[256];
        std::snprintf(err, sizeof(err), "\"event\":\"video_encoder\",\"step\":%d,\"ok\":false,\"stage\":\"sink\",\"hr\":%ld",
                      stepOrder, static_cast<long>(hr));
        WriteLogLine(err);
        const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, static_cast<long>(hr));
        LeaveCriticalSection(&g_VideoLock);
        return started;
    }

    IMFMediaType* outType = nullptr;
    hr = MFCreateMediaType(&outType);
    if (SUCCEEDED(hr)) {
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(outType, &g_VideoStreamIndex);
        outType->Release();
    }

    if (SUCCEEDED(hr)) {
        IMFMediaType* inType = nullptr;
        hr = MFCreateMediaType(&inType);
        if (SUCCEEDED(hr)) {
            inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, width, height);
            MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            // Explicit positive stride encodes top-down BGRA orientation.
            inType->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4);
            hr = writer->SetInputMediaType(g_VideoStreamIndex, inType, nullptr);
            inType->Release();
        }
    }

    if (SUCCEEDED(hr)) {
        hr = writer->BeginWriting();
    }

    if (FAILED(hr)) {
        writer->Release();
        char err[256];
        std::snprintf(err, sizeof(err),
                      "\"event\":\"video_encoder\",\"step\":%d,\"ok\":false,\"stage\":\"config\",\"hr\":%ld",
                      stepOrder, static_cast<long>(hr));
        WriteLogLine(err);
        DeleteFileA(resolvedPath.c_str());
        const bool started = StartFrameSequence(resolvedPath, width, height, fps, stepOrder, static_cast<long>(hr));
        LeaveCriticalSection(&g_VideoLock);
        return started;
    }

    QueryPerformanceFrequency(&g_QpcFreq);
    QueryPerformanceCounter(&g_VideoStartQpc);
    g_VideoWriter = writer;
    g_VideoPath = resolvedPath;
    g_VideoWidth = width;
    g_VideoHeight = height;
    g_VideoFps = fps;
    g_VideoBitrate = bitrate;
    g_VideoFramesWritten = 0;
    g_VideoNextTarget100ns = 0;
    g_VideoLastSampleTime100ns = -1;
    g_VideoDstBgra.resize(static_cast<size_t>(width) * height * 4);
    g_VideoFirstFrame = g_TotalFrames;
    g_VideoSubmitted = 0;
    g_VideoReadFailed = false;
    g_VideoRecording = true;

    char msg[1024];
    std::snprintf(
        msg, sizeof(msg),
        "\"event\":\"video_start\",\"step\":%d,\"path\":\"%s\",\"ok\":true,\"width\":%u,\"height\":%u,\"fps\":%u,\"bitrate\":%u",
        stepOrder, JsonEscape(resolvedPath).c_str(), width, height, fps, bitrate);
    WriteLogLine(msg);
    LeaveCriticalSection(&g_VideoLock);
    return true;
}

void StopVideoCaptureIfActive(const char* reason, int stepOrder) {
    if (!g_VideoLockInitialized) {
        return;
    }
    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording || (!g_VideoWriter && !g_VideoFrames)) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    const double durationS =
        (g_QpcFreq.QuadPart > 0)
            ? static_cast<double>(nowQpc.QuadPart - g_VideoStartQpc.QuadPart) /
                  static_cast<double>(g_QpcFreq.QuadPart)
            : 0.0;

    HRESULT hr = g_EncoderQueue.Finish();
    if (SUCCEEDED(hr) && (g_VideoFramesWritten != g_VideoSubmitted || g_VideoReadFailed)) hr = E_FAIL;
    const HRESULT pngHr = g_PngQueue.Finish();
    if (SUCCEEDED(hr)) hr = pngHr;
    if (g_VideoWriter != nullptr) {
        const HRESULT finalized = g_VideoWriter->Finalize();
        if (SUCCEEDED(hr)) hr = finalized;
        g_VideoWriter->Release();
        g_VideoWriter = nullptr;
    }
    g_VideoRecording = false;
    std::string sheetPath;
    if (g_VideoSheet && !g_VideoSheetFrames.empty()) {
        sheetPath = PathWithoutExtension(g_VideoPath) + "_sheet.png";
        const uint32_t tw = (std::min)(g_VideoWidth, 400u);
        if (!ComposeContactSheet(sheetPath, g_VideoSheetFrames, g_VideoSheetTimes, tw, tw * g_VideoHeight / g_VideoWidth)) {
            sheetPath.clear();
        }
    }
    g_VideoSheetFrames.clear();
    g_VideoSheetTimes.clear();

    uint64_t fileBytes = 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExA(g_VideoPath.c_str(), GetFileExInfoStandard, &fad)) {
        fileBytes = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }

    char msg[1024];
    std::snprintf(
        msg, sizeof(msg),
        "\"event\":\"video_stop\",\"step\":%d,\"reason\":\"%s\",\"path\":\"%s\",\"ok\":%s,\"format\":\"%s\",\"frames_written\":%d,\"frames_submitted\":%d,\"frame_clock\":%s,\"wall_s\":%.3f,\"duration_s\":%.3f,\"bytes\":%llu,\"hr\":%ld,\"sheet\":\"%s\"",
        stepOrder, reason ? reason : "step", JsonEscape(g_VideoFrames ? g_VideoFramesDir : g_VideoPath).c_str(),
        SUCCEEDED(hr) ? "true" : "false", g_VideoFrames ? "frames" : "mp4", g_VideoFramesWritten,
        g_VideoSubmitted, g_VideoFrameClock ? "true" : "false", durationS,
        g_VideoFrameClock ? static_cast<double>(g_VideoFramesWritten) / g_VideoFps : durationS,
        static_cast<unsigned long long>(fileBytes), static_cast<long>(hr), JsonEscape(sheetPath).c_str());
    WriteLogLine(msg);
    LeaveCriticalSection(&g_VideoLock);
}

void MaybeCaptureVideoFrame(void* pipeline) {
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        return;
    }

    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording || (!g_VideoWriter && !g_VideoFrames)) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    LONGLONG elapsed100ns =
        (g_QpcFreq.QuadPart > 0)
            ? static_cast<LONGLONG>(
                  (static_cast<double>(nowQpc.QuadPart - g_VideoStartQpc.QuadPart) * 10000000.0) /
                  static_cast<double>(g_QpcFreq.QuadPart))
            : 0;

    const LONGLONG frameDur100ns = 10000000LL / static_cast<LONGLONG>(g_VideoFps);
    if (g_VideoFrameClock) {
        // Select the first simulation frame at or after each output time.
        const int frame = g_TotalFrames - g_VideoFirstFrame;
        if (frame * double(g_VideoFps) < g_VideoSubmitted * g_Config.virtualClockFps) {
            LeaveCriticalSection(&g_VideoLock);
            return;
        }
        elapsed100ns = g_VideoSubmitted * 10000000LL / g_VideoFps;
    } else if (elapsed100ns < g_VideoNextTarget100ns) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    RpLockData lock = {};
    if (g_OrigLockBuffer(pipeline, &lock) != kGrOk) {
        if (g_VideoFrameClock) g_VideoReadFailed = true;
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    CaptureStats dummy{};
    std::vector<uint8_t> pixels;
    const bool converted = CopyLockDataToBgra(lock, pixels, false, &dummy);
    g_OrigUnlockBuffer(pipeline);
    if (!converted || lock.width == 0 || lock.height == 0) {
        if (g_VideoFrameClock) g_VideoReadFailed = true;
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    if (g_VideoAnnotate) {
        // progress = <seconds>: the bar of the recording's time against the planned length.
        if (g_VideoProgressLength > 0.0) {
            g_SceneProgressSeconds = static_cast<double>(elapsed100ns) / 10000000.0;
            g_SceneProgressLength = g_VideoProgressLength;
        }
        ComposeAnnotationsInto(pixels.data(), lock.width, lock.height, false, g_VideoFrameClock ? 1 : 2);
        g_SceneProgressSeconds = -1.0;
    }
    ComposeOverlayInto(pixels.data(), lock.width, lock.height);
    g_EncoderQueue.Submit([pixels = std::move(pixels), width = lock.width, height = lock.height,
                           elapsed100ns, frameDur100ns] {
        return EncodeVideoFrame(pixels, width, height, elapsed100ns, frameDur100ns);
    });
    ++g_VideoSubmitted;
    if (!g_VideoFrameClock) {
        g_VideoNextTarget100ns = (elapsed100ns / frameDur100ns + 1) * frameDur100ns;
    }
    LeaveCriticalSection(&g_VideoLock);
}

}  // namespace probe
