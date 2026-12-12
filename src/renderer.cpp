#include "renderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

namespace {
    constexpr D2D1_COLOR_F kDefaultAccent = { 0.24f, 0.84f, 0.56f, 1.0f };

    template <typename T>
    T clampSafe(T val, T lo, T hi) {
        if (hi < lo) return lo;
        return std::clamp(val, lo, hi);
    }

    bool pointInRect(float x, float y, const D2D1_RECT_F& r) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    void configureEllipsis(IDWriteFactory* factory, IDWriteTextFormat* fmt) {
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(fmt, &ellipsis))) {
            DWRITE_TRIMMING trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            fmt->SetTrimming(&trimming, ellipsis.Get());
        }
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    std::wstring formatTimeMs(int64_t ms) {
        if (ms < 0) ms = 0;
        int64_t totalSec = ms / 1000;
        int64_t hrs = totalSec / 3600;
        int64_t mins = (totalSec % 3600) / 60;
        int64_t secs = totalSec % 60;
        wchar_t buf[32] = {};
        if (hrs > 0) {
            std::swprintf(buf, ARRAYSIZE(buf), L"%lld:%02lld:%02lld", hrs, mins, secs);
        } else {
            std::swprintf(buf, ARRAYSIZE(buf), L"%lld:%02lld", mins, secs);
        }
        return buf;
    }

    int displayTemp(float tempC, bool useF) {
        return static_cast<int>(std::round(useF ? (tempC * 9.0f / 5.0f + 32.0f) : tempC));
    }

    D2D1_COLOR_F chikooSpeedColor(float wpm) {
        if (wpm >= 80.0f) return D2D1::ColorF(1.00f, 0.36f, 0.42f, 1.0f); // Coral
        if (wpm >= 50.0f) return D2D1::ColorF(1.00f, 0.72f, 0.22f, 1.0f); // Amber
        if (wpm >= 20.0f) return D2D1::ColorF(0.24f, 0.86f, 0.54f, 1.0f); // Green
        return D2D1::ColorF(0.78f, 0.82f, 0.90f, 1.0f);                   // Neutral white
    }

    D2D1_COLOR_F pomodoroAccentColor(const PomodoroSnapshot& pom) {
        if (pom.isCustomMode) return D2D1::ColorF(0.68f, 0.46f, 1.00f, 1.0f); // Custom Violet
        switch (pom.phase) {
        case PomodoroPhase::ShortBreak: return D2D1::ColorF(0.24f, 0.86f, 0.56f, 1.0f); // Emerald
        case PomodoroPhase::LongBreak:  return D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f); // Sky Blue
        default:                        return D2D1::ColorF(1.00f, 0.42f, 0.36f, 1.0f); // Focus Coral
        }
    }

    struct PomodoroLayout {
        D2D1_RECT_F modeToggle{};
        D2D1_RECT_F preset{};
        D2D1_RECT_F minus5{};
        D2D1_RECT_F minus1{};
        D2D1_RECT_F plus1{};
        D2D1_RECT_F plus5{};
        D2D1_RECT_F startPause{};
        D2D1_RECT_F reset{};
        D2D1_RECT_F skip{};
    };

    PomodoroLayout computePomodoroLayout(float logicalW, float notchW, bool customMode) {
        const float cx = logicalW * 0.5f;
        const float xL = cx - notchW * 0.5f;
        const float xR = cx + notchW * 0.5f;
        const float padX = 24.0f;
        const float statsLeft = xL + padX + 128.0f;
        const float btnTop = 148.0f;
        const float btnBot = 184.0f;

        PomodoroLayout l;
        l.preset     = D2D1::RectF(xR - 90.0f, 38.0f, xR - padX, 60.0f);
        l.modeToggle = D2D1::RectF(xR - 170.0f, 38.0f, xR - 96.0f, 60.0f);

        const float adjTop = 110.0f;
        const float adjBot = 136.0f;
        const float adjW = 73.0f;
        const float adjGap = 8.0f;
        l.minus5 = D2D1::RectF(statsLeft, adjTop, statsLeft + adjW, adjBot);
        l.minus1 = D2D1::RectF(statsLeft + (adjW + adjGap), adjTop, statsLeft + 2.0f * adjW + adjGap, adjBot);
        l.plus1  = D2D1::RectF(statsLeft + 2.0f * (adjW + adjGap), adjTop, statsLeft + 3.0f * adjW + 2.0f * adjGap, adjBot);
        l.plus5  = D2D1::RectF(statsLeft + 3.0f * (adjW + adjGap), adjTop, statsLeft + 4.0f * adjW + 3.0f * adjGap, adjBot);

        if (customMode) {
            l.startPause = D2D1::RectF(statsLeft, btnTop, statsLeft + 153.0f, btnBot);
            l.reset      = D2D1::RectF(statsLeft + 163.0f, btnTop, statsLeft + 316.0f, btnBot);
            l.skip       = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
        } else {
            l.startPause = D2D1::RectF(statsLeft, btnTop, statsLeft + 116.0f, btnBot);
            l.reset      = D2D1::RectF(statsLeft + 126.0f, btnTop, statsLeft + 216.0f, btnBot);
            l.skip       = D2D1::RectF(statsLeft + 226.0f, btnTop, statsLeft + 316.0f, btnBot);
        }
        return l;
    }
}

bool Renderer::initialize(HWND hwnd, UINT physWidth, UINT physHeight, float dpi) {
    if (dpi < 48.0f) dpi = 96.0f;
    m_logicalWidth = static_cast<float>(physWidth) * 96.0f / dpi;
    m_logicalHeight = static_cast<float>(physHeight) * 96.0f / dpi;

    if (!createDeviceResources()) return false;
    if (!createSwapChainResources(hwnd, physWidth, physHeight, dpi)) return false;
    return true;
}

bool Renderer::resize(UINT physWidth, UINT physHeight, float dpi) {
    if (!m_swapChain || !m_d2dContext || physWidth == 0 || physHeight == 0) return false;
    if (dpi < 48.0f) dpi = 96.0f;

    m_logicalWidth = static_cast<float>(physWidth) * 96.0f / dpi;
    m_logicalHeight = static_cast<float>(physHeight) * 96.0f / dpi;

    m_d2dContext->SetTarget(nullptr);
    m_d2dTarget.Reset();

    HRESULT hr = m_swapChain->ResizeBuffers(2, physWidth, physHeight, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
    if (FAILED(hr)) return false;

    ComPtr<IDXGISurface> surface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;

    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        dpi, dpi);

    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_d2dTarget))) {
        return false;
    }

    m_d2dContext->SetTarget(m_d2dTarget.Get());
    m_d2dContext->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    m_d2dContext->SetDpi(dpi, dpi);

    if (m_dcompDevice) {
        m_dcompDevice->Commit();
    }
    return true;
}

bool Renderer::createDeviceResources() {
    UINT creationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, creationFlags,
        featureLevels, ARRAYSIZE(featureLevels), D3D11_SDK_VERSION,
        &m_d3dDevice, nullptr, nullptr);
    if (FAILED(hr)) return false;

    if (FAILED(m_d3dDevice.As(&m_dxgiDevice))) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf()))) return false;
    if (FAILED(m_d2dFactory->CreateDevice(m_dxgiDevice.Get(), &m_d2dDevice))) return false;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext))) return false;

    m_d2dContext->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    D2D1_STROKE_STYLE_PROPERTIES strokeProps =
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
    m_d2dFactory->CreateStrokeStyle(strokeProps, nullptr, 0, &m_roundStroke);

    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.02f, 0.02f, 0.02f, 1.0f), &m_fillBrush);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f), &m_borderBrush);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.96f, 0.96f, 0.98f, 1.0f), &m_textBrush);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.65f, 0.67f, 0.72f, 1.0f), &m_subtextBrush);
    m_d2dContext->CreateSolidColorBrush(m_accentColor, &m_accentBrush);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), &m_btnBgBrush);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.11f, 0.73f, 0.33f, 1.0f), &m_logoBrush);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf())))) {
        return false;
    }

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        16.5f, L"en-US", &m_titleFormat);
    m_titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"en-US", &m_artistFormat);
    configureEllipsis(m_dwriteFactory.Get(), m_artistFormat.Get());

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"en-US", &m_compactFormat);
    m_compactFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_compactFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        11.0f, L"en-US", &m_badgeFormat);
    m_badgeFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    configureEllipsis(m_dwriteFactory.Get(), m_badgeFormat.Get());

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10.5f, L"en-US", &m_timeFormat);
    m_timeFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_timeFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10.5f, L"en-US", &m_timeRightFormat);
    m_timeRightFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_timeRightFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_timeRightFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    m_dwriteFactory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        8.5f, L"en-US", &m_microFormat);
    if (m_microFormat) {
        m_microFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_microFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_microFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&m_wicFactory));

    return true;
}

bool Renderer::createSwapChainResources(HWND hwnd, UINT physWidth, UINT physHeight, float dpi) {
    if (dpi < 48.0f) dpi = 96.0f;

    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(m_dxgiDevice->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = physWidth;
    desc.Height = physHeight;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    if (FAILED(factory->CreateSwapChainForComposition(m_dxgiDevice.Get(), &desc, nullptr, &m_swapChain))) {
        return false;
    }

    ComPtr<IDXGISurface> surface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;

    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        dpi, dpi);

    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_d2dTarget))) {
        return false;
    }

    m_d2dContext->SetTarget(m_d2dTarget.Get());
    m_d2dContext->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    m_d2dContext->SetDpi(dpi, dpi);

    if (FAILED(DCompositionCreateDevice(m_dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)))) return false;
    if (FAILED(m_dcompDevice->CreateTargetForHwnd(hwnd, TRUE, &m_dcompTarget))) return false;
    if (FAILED(m_dcompDevice->CreateVisual(&m_dcompVisual))) return false;

    m_dcompVisual->SetContent(m_swapChain.Get());
    m_dcompTarget->SetRoot(m_dcompVisual.Get());
    m_dcompDevice->Commit();

    return true;
}

void Renderer::extractDominantColor(IWICBitmapSource* source) {
    m_accentColor = kDefaultAccent;
    if (!source) return;

    UINT w = 0, h = 0;
    if (FAILED(source->GetSize(&w, &h)) || w == 0 || h == 0) return;

    const UINT stride = w * 4;
    std::vector<uint8_t> pixels(static_cast<size_t>(stride) * h);
    if (FAILED(source->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()))) {
        return;
    }

    const UINT stepX = std::max<UINT>(1, w / 24);
    const UINT stepY = std::max<UINT>(1, h / 24);

    double sumR = 0.0, sumG = 0.0, sumB = 0.0, totalW = 0.0;

    for (UINT y = 0; y < h; y += stepY) {
        for (UINT x = 0; x < w; x += stepX) {
            const uint8_t* p = &pixels[static_cast<size_t>(y) * stride + x * 4];
            uint8_t b = p[0], g = p[1], r = p[2], a = p[3];
            if (a < 180) continue;

            uint8_t maxC = std::max({ r, g, b });
            uint8_t minC = std::min({ r, g, b });
            if (maxC < 45 || minC > 225) continue;

            float sat = (maxC > 0) ? static_cast<float>(maxC - minC) / static_cast<float>(maxC) : 0.0f;
            if (sat < 0.18f) continue;

            double weight = static_cast<double>(sat * sat) * (0.4 + 0.6 * (maxC / 255.0));
            sumR += (r / 255.0) * weight;
            sumG += (g / 255.0) * weight;
            sumB += (b / 255.0) * weight;
            totalW += weight;
        }
    }

    if (totalW > 0.05) {
        float r = static_cast<float>(sumR / totalW);
        float g = static_cast<float>(sumG / totalW);
        float b = static_cast<float>(sumB / totalW);

        float maxC = std::max({ r, g, b });
        if (maxC > 0.01f && maxC < 0.85f) {
            float boost = 0.85f / maxC;
            r = std::min(1.0f, r * boost);
            g = std::min(1.0f, g * boost);
            b = std::min(1.0f, b * boost);
        }
        m_accentColor = D2D1::ColorF(r, g, b, 1.0f);
    }

    if (m_accentBrush) {
        m_accentBrush->SetColor(m_accentColor);
    }
}

void Renderer::updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version) {
    if (version == m_loadedArtVersion) return;
    m_loadedArtVersion = version;
    m_albumArt.Reset();
    m_accentColor = kDefaultAccent;
    if (m_accentBrush) m_accentBrush->SetColor(m_accentColor);

    if (bytes.empty() || !m_wicFactory || !m_d2dContext) return;

    ComPtr<IWICStream> stream;
    if (FAILED(m_wicFactory->CreateStream(&stream))) return;
    if (FAILED(stream->InitializeFromMemory(
            const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size())))) return;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(m_wicFactory->CreateDecoderFromStream(
            stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) return;

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return;

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(m_wicFactory->CreateFormatConverter(&converter))) return;
    if (FAILED(converter->Initialize(
            frame.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return;

    extractDominantColor(converter.Get());
    m_d2dContext->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &m_albumArt);
}

ComPtr<ID2D1PathGeometry> Renderer::buildNotchGeometry(const NotchVisualState& s) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(m_d2dFactory->CreatePathGeometry(&path))) return nullptr;
    if (FAILED(path->Open(&sink))) return nullptr;

    const float cx = m_logicalWidth * 0.5f;
    const float w = std::max(s.width, 40.0f);
    const float h = std::max(s.height, 2.0f);
    const float earR = clampSafe(s.earRadius, 0.0f, std::max(0.0f, h * 0.45f));
    const float botR = clampSafe(s.bottomRadius, 0.0f, std::max(0.0f, std::min(w * 0.45f, h - earR - 0.05f)));

    const float xL = cx - w * 0.5f;
    const float xR = cx + w * 0.5f;

    sink->BeginFigure(D2D1::Point2F(xL - earR, 0.0f), D2D1_FIGURE_BEGIN_FILLED);
    if (earR > 0.1f) {
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(xL, earR), D2D1::SizeF(earR, earR), 0.0f,
            D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    }
    sink->AddLine(D2D1::Point2F(xL, h - botR));
    if (botR > 0.1f) {
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(xL + botR, h), D2D1::SizeF(botR, botR), 0.0f,
            D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    }
    sink->AddLine(D2D1::Point2F(xR - botR, h));
    if (botR > 0.1f) {
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(xR, h - botR), D2D1::SizeF(botR, botR), 0.0f,
            D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    }
    sink->AddLine(D2D1::Point2F(xR, earR));
    if (earR > 0.1f) {
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(xR + earR, 0.0f), D2D1::SizeF(earR, earR), 0.0f,
            D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return path;
}

std::wstring Renderer::formatBadgeText(const NotchVisualState& s) const {
    if (s.sourceApp.empty()) return L"";
    if (s.sessionCount > 1) {
        wchar_t suffix[32] = {};
        std::swprintf(suffix, ARRAYSIZE(suffix), L"  %d/%d \x21C4", s.sessionIndex + 1, s.sessionCount);
        return s.sourceApp + suffix;
    }
    return s.sourceApp;
}

Renderer::ButtonLayout Renderer::computeLayout(const NotchVisualState& s) const {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    ButtonLayout layout;

    std::wstring badgeLabel = formatBadgeText(s);
    float textW = 54.0f;
    if (m_dwriteFactory && m_badgeFormat && !badgeLabel.empty()) {
        ComPtr<IDWriteTextLayout> tl;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
                badgeLabel.c_str(), static_cast<UINT32>(badgeLabel.size()),
                m_badgeFormat.Get(), 220.0f, 24.0f, &tl))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(tl->GetMetrics(&m))) {
                textW = std::min(m.widthIncludingTrailingWhitespace, 185.0f);
            }
        }
    }
    layout.badge = D2D1::RectF(xL + padX, 34.0f, xL + padX + 28.0f + textW + 10.0f, 58.0f);

    const float barY = 150.0f;
    const float timeColW = 40.0f;
    layout.seekTrack = D2D1::RectF(xL + padX + timeColW, barY - 2.0f, xR - padX - timeColW, barY + 2.0f);
    layout.seekHit   = D2D1::RectF(layout.seekTrack.left - 4.0f, barY - 10.0f,
                                   layout.seekTrack.right + 4.0f, barY + 10.0f);

    const float btnY = 170.0f;
    const float btnSize = 38.0f;
    const float gap = 12.0f;
    const float startX = xL + padX;
    layout.prev      = D2D1::RectF(startX, btnY, startX + btnSize, btnY + btnSize);
    layout.playPause = D2D1::RectF(startX + (btnSize + gap), btnY,
                                   startX + 2.0f * btnSize + gap, btnY + btnSize);
    layout.next      = D2D1::RectF(startX + 2.0f * (btnSize + gap), btnY,
                                   startX + 3.0f * btnSize + 2.0f * gap, btnY + btnSize);
    return layout;
}

MediaButton Renderer::hitTestMediaButton(float lx, float ly, const NotchVisualState& state) const {
    if (!state.hasMedia || state.height < 140.0f) return MediaButton::None;
    if (state.activeTab != 0 || state.tabSlide > 0.35f) return MediaButton::None;

    float adjY = ly - state.offsetY;
    ButtonLayout b = computeLayout(state);

    if (state.sessionCount > 1 && pointInRect(lx, adjY, b.badge)) return MediaButton::SwitchSession;
    if (state.durationMs > 0 && pointInRect(lx, adjY, b.seekHit)) return MediaButton::SeekBar;
    if (pointInRect(lx, adjY, b.prev)) return MediaButton::Previous;
    if (pointInRect(lx, adjY, b.playPause)) return MediaButton::PlayPause;
    if (pointInRect(lx, adjY, b.next)) return MediaButton::Next;
    return MediaButton::None;
}

bool Renderer::hitTestSeekBar(float lx, float ly, const NotchVisualState& state, float& outProgress) const {
    if (!state.hasMedia || state.durationMs <= 0 || state.height < 140.0f) return false;
    if (!state.isScrubbing && (state.activeTab != 0 || state.tabSlide > 0.35f)) return false;

    ButtonLayout b = computeLayout(state);
    float adjY = ly - state.offsetY;

    if (!state.isScrubbing && !pointInRect(lx, adjY, b.seekHit)) {
        return false;
    }

    float trackW = std::max(1.0f, b.seekTrack.right - b.seekTrack.left);
    outProgress = clampSafe((lx - b.seekTrack.left) / trackW, 0.0f, 1.0f);
    return true;
}

int Renderer::hitTestTabBar(float lx, float ly, const NotchVisualState& state) const {
    if (state.height < 140.0f) return -1;
    float adjY = ly - state.offsetY;
    if (adjY < 6.0f || adjY > 30.0f) return -1;

    const float cx = m_logicalWidth * 0.5f;
    const float pillW = 52.0f;
    const float gap = 3.0f;
    const float totalW = pillW * 7.0f + gap * 6.0f;
    const float startX = cx - totalW * 0.5f;

    for (int i = 0; i < 7; ++i) {
        float left = startX + i * (pillW + gap);
        if (lx >= left && lx <= left + pillW) return i;
    }
    return -1;
}

bool Renderer::hitTestMixerRow(float lx, float ly, const NotchVisualState& state,
                               int& outRow, bool& outIsMuteBtn, float& outVolume) const {
    if (state.height < 140.0f || state.mixerApps.empty()) return false;
    if (state.draggingMixerRow < 0 &&
        (state.activeTab != 2 || std::fabs(state.tabSlide - 2.0f) > 0.35f)) {
        return false;
    }

    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - state.width * 0.5f;
    const float xR = cx + state.width * 0.5f;
    const float padX = 24.0f;
    const float trackLeft = xL + padX + 126.0f;
    const float trackRight = xR - padX - 42.0f;
    const float trackW = std::max(1.0f, trackRight - trackLeft);

    if (state.draggingMixerRow >= 0 && state.draggingMixerRow < static_cast<int>(state.mixerApps.size())) {
        outRow = state.draggingMixerRow;
        outIsMuteBtn = false;
        outVolume = clampSafe((lx - trackLeft) / trackW, 0.0f, 1.0f);
        return true;
    }

    float adjY = ly - state.offsetY;
    const float startY = 66.0f;
    const float rowH = 34.0f;

    for (int i = 0; i < static_cast<int>(state.mixerApps.size()) && i < 4; ++i) {
        float top = startY + i * rowH;
        if (adjY >= top && adjY <= top + rowH - 2.0f) {
            D2D1_RECT_F muteRect = D2D1::RectF(xL + padX, top + 3.0f, xL + padX + 26.0f, top + 29.0f);
            if (pointInRect(lx, adjY, muteRect)) {
                outRow = i;
                outIsMuteBtn = true;
                outVolume = state.mixerApps[i].volume;
                return true;
            }
            if (lx >= trackLeft - 6.0f && lx <= trackRight + 6.0f) {
                outRow = i;
                outIsMuteBtn = false;
                outVolume = clampSafe((lx - trackLeft) / trackW, 0.0f, 1.0f);
                return true;
            }
        }
    }
    return false;
}

bool Renderer::hitTestChikooReset(float lx, float ly, const NotchVisualState& state) const {
    if (state.height < 140.0f || state.activeTab != 3 || std::fabs(state.tabSlide - 3.0f) > 0.35f) return false;
    const float cx = m_logicalWidth * 0.5f;
    const float xR = cx + state.width * 0.5f;
    D2D1_RECT_F resetRect = D2D1::RectF(xR - 78.0f, 38.0f, xR - 24.0f, 62.0f);
    return pointInRect(lx, ly - state.offsetY, resetRect);
}

bool Renderer::hitTestChikooBubble(float lx, float ly, const NotchVisualState& state) const {
    if (state.chikooBubbleAlpha < 0.35f) return false;

    const float cxNotch = m_logicalWidth * 0.5f;
    const float xR = cxNotch + state.width * 0.5f;
    const float baseR = 20.0f;
    const float startX = xR - baseR * 0.5f;
    const float targetX = xR + state.earRadius + 10.0f + baseR;
    const float bx = startX + (targetX - startX) * state.chikooBubbleAlpha;
    const float by = clampSafe(state.height * 0.5f, baseR + 2.0f, 26.0f);

    float dx = lx - bx;
    float dy = (ly - state.offsetY) - by;
    return (dx * dx + dy * dy) <= ((baseR + 4.0f) * (baseR + 4.0f));
}

bool Renderer::hitTestSettingsGear(float lx, float ly, const NotchVisualState& state) const {
    if (state.height < 140.0f) return false;
    const float cx = m_logicalWidth * 0.5f;
    const float xR = cx + state.width * 0.5f;
    D2D1_RECT_F r = D2D1::RectF(xR - 48.0f, 0.0f, xR - 12.0f, 36.0f);
    return pointInRect(lx, ly - state.offsetY, r);
}

PomodoroButton Renderer::hitTestPomodoroButton(float lx, float ly, const NotchVisualState& state) const {
    if (state.height < 140.0f || state.activeTab != 4 || std::fabs(state.tabSlide - 4.0f) > 0.35f) {
        return PomodoroButton::None;
    }
    float adjY = ly - state.offsetY;
    const bool custom = state.pomodoro.isCustomMode;
    PomodoroLayout l = computePomodoroLayout(m_logicalWidth, state.width, custom);

    if (pointInRect(lx, adjY, l.modeToggle)) return PomodoroButton::ToggleMode;
    if (pointInRect(lx, adjY, l.preset))     return PomodoroButton::Preset;
    if (pointInRect(lx, adjY, l.startPause)) return PomodoroButton::StartPause;
    if (pointInRect(lx, adjY, l.reset))      return PomodoroButton::Reset;

    if (custom) {
        if (pointInRect(lx, adjY, l.minus5)) return PomodoroButton::Minus5;
        if (pointInRect(lx, adjY, l.minus1)) return PomodoroButton::Minus1;
        if (pointInRect(lx, adjY, l.plus1))  return PomodoroButton::Plus1;
        if (pointInRect(lx, adjY, l.plus5))  return PomodoroButton::Plus5;
    } else {
        if (pointInRect(lx, adjY, l.skip))   return PomodoroButton::Skip;
    }
    return PomodoroButton::None;
}

ClipboardAction Renderer::hitTestClipboard(float lx, float ly, const NotchVisualState& state, int& outRow) const {
    outRow = -1;
    if (state.height < 140.0f || !state.clipboardEnabled ||
        state.activeTab != 5 || std::fabs(state.tabSlide - 5.0f) > 0.35f) {
        return ClipboardAction::None;
    }

    float adjY = ly - state.offsetY;
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - state.width * 0.5f;
    const float xR = cx + state.width * 0.5f;
    const float padX = 24.0f;

    D2D1_RECT_F clearRect = D2D1::RectF(xR - 78.0f, 38.0f, xR - padX, 60.0f);
    if (!state.clipboard.items.empty() && pointInRect(lx, adjY, clearRect)) {
        return ClipboardAction::ClearUnpinned;
    }

    const float startY = 66.0f;
    const float rowH = 34.0f;
    const int count = std::min<int>(static_cast<int>(state.clipboard.items.size()), 4);

    for (int i = 0; i < count; ++i) {
        float top = startY + i * rowH;
        D2D1_RECT_F rowRect = D2D1::RectF(xL + padX, top + 1.0f, xR - padX, top + rowH - 3.0f);
        if (!pointInRect(lx, adjY, rowRect)) continue;

        outRow = i;
        D2D1_RECT_F pinRect = D2D1::RectF(xL + padX + 2.0f, top + 2.0f, xL + padX + 28.0f, top + rowH - 4.0f);
        if (pointInRect(lx, adjY, pinRect)) {
            return ClipboardAction::PinItem;
        }
        D2D1_RECT_F delRect = D2D1::RectF(xR - padX - 28.0f, top + 2.0f, xR - padX - 2.0f, top + rowH - 4.0f);
        if (pointInRect(lx, adjY, delRect)) {
            return ClipboardAction::DeleteItem;
        }
        return ClipboardAction::CopyItem;
    }
    return ClipboardAction::None;
}

CalendarAction Renderer::hitTestCalendar(float lx, float ly, const NotchVisualState& state, int& outRow) const {
    outRow = -1;
    if (state.height < 140.0f || !state.calendarEnabled ||
        state.activeTab != 6 || state.tabSlide < 5.65f) {
        return CalendarAction::None;
    }

    float adjY = ly - state.offsetY;
    const float cx = m_logicalWidth * 0.5f;
    const float xR = cx + state.width * 0.5f;
    const float padX = 24.0f;
    const auto& cal = state.calendar;

    // Top-right header pills
    D2D1_RECT_F icsBtn = D2D1::RectF(xR - 64.0f, 38.0f, xR - padX, 60.0f);
    if (pointInRect(lx, adjY, icsBtn)) {
        return CalendarAction::OpenFolder;
    }

    if (cal.googleSignedIn) {
        D2D1_RECT_F syncBtn = D2D1::RectF(xR - 114.0f, 38.0f, xR - 70.0f, 60.0f);
        if (pointInRect(lx, adjY, syncBtn)) {
            return CalendarAction::SyncNow;
        }
        D2D1_RECT_F signOutBtn = D2D1::RectF(xR - 184.0f, 38.0f, xR - 120.0f, 60.0f);
        if (pointInRect(lx, adjY, signOutBtn)) {
            return CalendarAction::GoogleSignOut;
        }
    } else if (!cal.googleAuthInProgress) {
        D2D1_RECT_F signInBtn = D2D1::RectF(xR - 170.0f, 38.0f, xR - 70.0f, 60.0f);
        if (pointInRect(lx, adjY, signInBtn)) {
            return CalendarAction::GoogleSignIn;
        }
    }

    // Center CTA buttons when neither Google nor local .ics is connected
    if (!cal.googleSignedIn && !cal.hasFile) {
        D2D1_RECT_F googleBtn = D2D1::RectF(cx - 134.0f, 134.0f, cx - 6.0f, 162.0f);
        if (!cal.googleAuthInProgress && pointInRect(lx, adjY, googleBtn)) {
            return CalendarAction::GoogleSignIn;
        }
        D2D1_RECT_F openBtn = D2D1::RectF(cx + 6.0f, 134.0f, cx + 134.0f, 162.0f);
        if (pointInRect(lx, adjY, openBtn)) {
            return CalendarAction::OpenFolder;
        }
        return CalendarAction::None;
    }

    const float startY = 66.0f;
    const float rowH = 34.0f;
    const int count = std::min<int>(static_cast<int>(cal.upcomingEvents.size()), 4);

    for (int i = 0; i < count; ++i) {
        const auto& ev = cal.upcomingEvents[i];
        if (ev.joinUrl.empty()) continue;
        float top = startY + i * rowH;
        D2D1_RECT_F joinRect = D2D1::RectF(xR - padX - 50.0f, top + 5.0f, xR - padX - 6.0f, top + 27.0f);
        if (pointInRect(lx, adjY, joinRect)) {
            outRow = i;
            return CalendarAction::JoinMeeting;
        }
    }
    return CalendarAction::None;
}

void Renderer::drawAmbientGlow(float xL, float artTop, float opacity) {
    D2D1_GRADIENT_STOP stops[2] = {
        { 0.0f, D2D1::ColorF(m_accentColor.r, m_accentColor.g, m_accentColor.b, 0.22f * opacity) },
        { 1.0f, D2D1::ColorF(m_accentColor.r, m_accentColor.g, m_accentColor.b, 0.0f) }
    };
    ComPtr<ID2D1GradientStopCollection> stopCol;
    if (FAILED(m_d2dContext->CreateGradientStopCollection(stops, 2, &stopCol))) return;

    D2D1_POINT_2F center = D2D1::Point2F(xL + 56.0f, artTop + 32.0f);
    ComPtr<ID2D1RadialGradientBrush> glowBrush;
    if (FAILED(m_d2dContext->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties(center, D2D1::Point2F(0.0f, 0.0f), 115.0f, 82.0f),
            stopCol.Get(), &glowBrush))) return;

    m_d2dContext->FillEllipse(D2D1::Ellipse(center, 115.0f, 82.0f), glowBrush.Get());
}

void Renderer::drawAlbumArt(const D2D1_RECT_F& rect, float radius, float opacity) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, radius, radius);
    if (m_albumArt) {
        ComPtr<ID2D1BitmapBrush> bmpBrush;
        if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(m_albumArt.Get(), &bmpBrush))) {
            auto bmpSize = m_albumArt->GetSize();
            float w = rect.right - rect.left;
            float h = rect.bottom - rect.top;
            D2D1::Matrix3x2F mat =
                D2D1::Matrix3x2F::Scale(w / bmpSize.width, h / bmpSize.height) *
                D2D1::Matrix3x2F::Translation(rect.left, rect.top);
            bmpBrush->SetTransform(mat);
            bmpBrush->SetOpacity(opacity);
            m_d2dContext->FillRoundedRectangle(rr, bmpBrush.Get());
            return;
        }
    }

    m_btnBgBrush->SetOpacity(0.18f * opacity);
    m_d2dContext->FillRoundedRectangle(rr, m_btnBgBrush.Get());
}

void Renderer::drawEqualizer(float x, float centerY, float animTime, bool playing, float opacity) {
    m_accentBrush->SetColor(m_accentColor);
    m_accentBrush->SetOpacity(opacity);
    const float barW = 2.6f;
    const float gap = 2.6f;

    for (int i = 0; i < 3; ++i) {
        float h = 4.0f;
        if (playing) {
            float phase = animTime * (7.5f + i * 2.1f) + i * 1.4f;
            h = 4.0f + 9.0f * (0.5f + 0.5f * std::sin(phase));
        }
        float bx = x + i * (barW + gap);
        D2D1_ROUNDED_RECT bar = D2D1::RoundedRect(
            D2D1::RectF(bx, centerY - h * 0.5f, bx + barW, centerY + h * 0.5f), 1.3f, 1.3f);
        m_d2dContext->FillRoundedRectangle(bar, m_accentBrush.Get());
    }
}

void Renderer::drawPlayerLogo(float cx, float cy, float r, const std::wstring& appName, float opacity) {
    auto drawCurve = [&](D2D1_POINT_2F p0, D2D1_POINT_2F ctrl, D2D1_POINT_2F p1, float strokeW, ID2D1Brush* brush) {
        ComPtr<ID2D1PathGeometry> g;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&sink))) {
            sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(ctrl, p1));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            m_d2dContext->DrawGeometry(g.Get(), brush, strokeW, m_roundStroke.Get());
        }
    };

    if (appName == L"Spotify") {
        m_logoBrush->SetColor(D2D1::ColorF(0.11f, 0.73f, 0.33f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_logoBrush.Get());

        m_fillBrush->SetOpacity(opacity);
        drawCurve({ cx - r * 0.56f, cy - r * 0.24f }, { cx, cy - r * 0.44f }, { cx + r * 0.58f, cy - r * 0.14f }, 1.25f, m_fillBrush.Get());
        drawCurve({ cx - r * 0.48f, cy + r * 0.04f }, { cx, cy - r * 0.12f }, { cx + r * 0.48f, cy + r * 0.12f }, 1.15f, m_fillBrush.Get());
        drawCurve({ cx - r * 0.38f, cy + r * 0.32f }, { cx, cy + r * 0.20f }, { cx + r * 0.38f, cy + r * 0.38f }, 1.05f, m_fillBrush.Get());
        m_fillBrush->SetOpacity(1.0f);
        return;
    }

    if (appName == L"YouTube Music") {
        m_logoBrush->SetColor(D2D1::ColorF(0.96f, 0.08f, 0.14f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_logoBrush.Get());

        m_textBrush->SetOpacity(opacity);
        m_d2dContext->DrawEllipse(
            D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.62f, r * 0.62f),
            m_textBrush.Get(), 0.95f);

        ComPtr<ID2D1PathGeometry> tri;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&tri)) && SUCCEEDED(tri->Open(&sink))) {
            sink->BeginFigure({ cx - r * 0.18f, cy - r * 0.30f }, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({ cx + r * 0.34f, cy });
            sink->AddLine({ cx - r * 0.18f, cy + r * 0.30f });
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            m_d2dContext->FillGeometry(tri.Get(), m_textBrush.Get());
        }
        return;
    }

    if (appName == L"Firefox") {
        m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.42f, 0.18f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_logoBrush.Get());

        m_logoBrush->SetColor(D2D1::ColorF(0.32f, 0.24f, 0.78f, 1.0f));
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + r * 0.08f, cy + r * 0.08f), r * 0.46f, r * 0.46f), m_logoBrush.Get());

        m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.78f, 0.20f, 1.0f));
        drawCurve({ cx - r * 0.55f, cy - r * 0.35f }, { cx - r * 0.10f, cy - r * 0.75f }, { cx + r * 0.52f, cy - r * 0.25f }, 1.6f, m_logoBrush.Get());
        return;
    }

    if (appName == L"Chrome") {
        m_logoBrush->SetColor(D2D1::ColorF(0.92f, 0.26f, 0.21f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_logoBrush.Get());

        m_logoBrush->SetColor(D2D1::ColorF(0.98f, 0.74f, 0.02f, 1.0f));
        drawCurve({ cx + r * 0.1f, cy - r * 0.58f }, { cx + r * 0.80f, cy }, { cx + r * 0.15f, cy + r * 0.62f }, 2.3f, m_logoBrush.Get());

        m_logoBrush->SetColor(D2D1::ColorF(0.20f, 0.66f, 0.33f, 1.0f));
        drawCurve({ cx - r * 0.62f, cy + r * 0.05f }, { cx - r * 0.45f, cy + r * 0.72f }, { cx + r * 0.15f, cy + r * 0.62f }, 2.3f, m_logoBrush.Get());

        m_textBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.48f, r * 0.48f), m_textBrush.Get());

        m_logoBrush->SetColor(D2D1::ColorF(0.26f, 0.52f, 0.96f, 1.0f));
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.36f, r * 0.36f), m_logoBrush.Get());
        return;
    }

    if (appName == L"Edge") {
        m_logoBrush->SetColor(D2D1::ColorF(0.00f, 0.55f, 0.90f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_logoBrush.Get());

        m_logoBrush->SetColor(D2D1::ColorF(0.22f, 0.85f, 0.66f, 1.0f));
        drawCurve({ cx - r * 0.58f, cy - r * 0.18f }, { cx, cy - r * 0.75f }, { cx + r * 0.60f, cy - r * 0.05f }, 2.0f, m_logoBrush.Get());

        m_fillBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + r * 0.06f, cy + r * 0.12f), r * 0.28f, r * 0.28f), m_fillBrush.Get());
        m_fillBrush->SetOpacity(1.0f);
        return;
    }

    if (appName == L"Apple Music") {
        m_logoBrush->SetColor(D2D1::ColorF(0.98f, 0.18f, 0.30f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        D2D1_ROUNDED_RECT tile = D2D1::RoundedRect(D2D1::RectF(cx - r, cy - r, cx + r, cy + r), 3.0f, 3.0f);
        m_d2dContext->FillRoundedRectangle(tile, m_logoBrush.Get());

        m_textBrush->SetOpacity(opacity);
        m_d2dContext->DrawLine({ cx - 1.5f, cy + 3.0f }, { cx - 1.5f, cy - 2.8f }, m_textBrush.Get(), 1.2f);
        m_d2dContext->DrawLine({ cx + 2.8f, cy + 2.0f }, { cx + 2.8f, cy - 3.6f }, m_textBrush.Get(), 1.2f);
        m_d2dContext->DrawLine({ cx - 1.5f, cy - 2.8f }, { cx + 2.8f, cy - 3.6f }, m_textBrush.Get(), 1.5f);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx - 2.6f, cy + 3.0f }, 1.6f, 1.2f), m_textBrush.Get());
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx + 1.7f, cy + 2.0f }, 1.6f, 1.2f), m_textBrush.Get());
        return;
    }

    if (appName == L"VLC") {
        m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.50f, 0.00f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        ComPtr<ID2D1PathGeometry> cone;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&cone)) && SUCCEEDED(cone->Open(&sink))) {
            sink->BeginFigure({ cx, cy - r * 0.88f }, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({ cx + r * 0.78f, cy + r * 0.78f });
            sink->AddLine({ cx - r * 0.78f, cy + r * 0.78f });
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            m_d2dContext->FillGeometry(cone.Get(), m_logoBrush.Get());
        }
        m_textBrush->SetOpacity(opacity);
        m_d2dContext->DrawLine({ cx - r * 0.34f, cy + r * 0.05f }, { cx + r * 0.34f, cy + r * 0.05f }, m_textBrush.Get(), 1.8f);
        return;
    }

    m_logoBrush->SetColor(m_accentColor);
    m_logoBrush->SetOpacity(opacity);
    m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), m_logoBrush.Get());

    m_fillBrush->SetOpacity(opacity);
    m_d2dContext->DrawLine({ cx + 1.0f, cy + 2.6f }, { cx + 1.0f, cy - 3.2f }, m_fillBrush.Get(), 1.3f);
    m_d2dContext->DrawLine({ cx + 1.0f, cy - 3.2f }, { cx + 3.6f, cy - 2.0f }, m_fillBrush.Get(), 1.3f);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ cx - 0.6f, cy + 2.6f }, 1.8f, 1.3f), m_fillBrush.Get());
    m_fillBrush->SetOpacity(1.0f);
}

void Renderer::drawPlayerBadge(const NotchVisualState& s, const D2D1_RECT_F& pillRect, float opacity) {
    std::wstring label = formatBadgeText(s);
    if (label.empty()) return;

    bool hovered = (s.sessionCount > 1 && s.hoveredButton == MediaButton::SwitchSession);
    m_btnBgBrush->SetOpacity((hovered ? 0.22f : 0.11f) * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pillRect, 12.0f, 12.0f), m_btnBgBrush.Get());

    float pillH = pillRect.bottom - pillRect.top;
    drawPlayerLogo(pillRect.left + 13.0f, pillRect.top + pillH * 0.5f, 6.8f, s.sourceApp, opacity);

    m_subtextBrush->SetOpacity((hovered ? 1.0f : 0.94f) * opacity);
    D2D1_RECT_F textRect = D2D1::RectF(pillRect.left + 25.0f, pillRect.top, pillRect.right - 8.0f, pillRect.bottom);
    m_d2dContext->DrawTextW(
        label.c_str(), static_cast<UINT32>(label.size()),
        m_badgeFormat.Get(), textRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Renderer::drawProgressBar(const NotchVisualState& s, const D2D1_RECT_F& trackRect, float opacity) {
    if (s.durationMs <= 0) return;

    const float padX = 24.0f;
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = (trackRect.top + trackRect.bottom) * 0.5f;

    float progress = clampSafe(static_cast<float>(s.positionMs) / static_cast<float>(s.durationMs), 0.0f, 1.0f);
    bool activeHover = s.isScrubbing || (s.hoveredButton == MediaButton::SeekBar);
    float halfH = activeHover ? 3.0f : 2.0f;

    D2D1_RECT_F rail = D2D1::RectF(trackRect.left, cy - halfH, trackRect.right, cy + halfH);
    m_btnBgBrush->SetOpacity(0.16f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, halfH, halfH), m_btnBgBrush.Get());

    float fillRight = trackRect.left + (trackRect.right - trackRect.left) * progress;
    if (fillRight > trackRect.left + 1.0f) {
        D2D1_RECT_F fill = D2D1::RectF(trackRect.left, cy - halfH, fillRight, cy + halfH);
        m_accentBrush->SetColor(m_accentColor);
        m_accentBrush->SetOpacity(opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(fill, halfH, halfH), m_accentBrush.Get());
    }

    if (activeHover) {
        m_textBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillRight, cy), 5.0f, 5.0f), m_textBrush.Get());
    }

    std::wstring elapsedStr = formatTimeMs(s.positionMs);
    std::wstring totalStr = formatTimeMs(s.durationMs);
    m_subtextBrush->SetOpacity(0.85f * opacity);

    D2D1_RECT_F leftTime = D2D1::RectF(xL + padX, cy - 8.0f, trackRect.left - 6.0f, cy + 8.0f);
    D2D1_RECT_F rightTime = D2D1::RectF(trackRect.right + 6.0f, cy - 8.0f, xR - padX, cy + 8.0f);
    m_d2dContext->DrawTextW(elapsedStr.c_str(), static_cast<UINT32>(elapsedStr.size()),
        m_timeFormat.Get(), leftTime, m_subtextBrush.Get());
    m_d2dContext->DrawTextW(totalStr.c_str(), static_cast<UINT32>(totalStr.size()),
        m_timeRightFormat.Get(), rightTime, m_subtextBrush.Get());
}

void Renderer::drawMarqueeText(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                               ID2D1Brush* brush, float animTime) {
    if (text.empty()) return;
    float boxW = rect.right - rect.left;
    float boxH = rect.bottom - rect.top;
    if (boxW <= 4.0f || boxH <= 4.0f) return;

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwriteFactory->CreateTextLayout(
            text.c_str(), static_cast<UINT32>(text.size()), fmt, 10000.0f, boxH, &layout))) {
        return;
    }

    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) return;

    m_d2dContext->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    if (metrics.widthIncludingTrailingWhitespace <= boxW + 1.0f) {
        m_d2dContext->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), brush);
    } else {
        m_marqueeActive = true;
        const float gap = 42.0f;
        const float scrollDist = metrics.widthIncludingTrailingWhitespace + gap;
        const float speed = 30.0f;
        const float pauseSec = 1.6f;
        const float cycleSec = pauseSec + (scrollDist / speed);

        float t = std::fmod(animTime, cycleSec);
        float offset = (t > pauseSec) ? ((t - pauseSec) * speed) : 0.0f;

        m_d2dContext->DrawTextLayout(D2D1::Point2F(rect.left - offset, rect.top), layout.Get(), brush);
        m_d2dContext->DrawTextLayout(D2D1::Point2F(rect.left - offset + scrollDist, rect.top), layout.Get(), brush);
    }

    m_d2dContext->PopAxisAlignedClip();
}

void Renderer::drawSpeakerIcon(float cx, float cy, float level, bool muted, float opacity) {
    bool isSilent = muted || level <= 0.005f;
    auto* iconBrush = isSilent ? m_subtextBrush.Get() : m_textBrush.Get();
    iconBrush->SetOpacity(opacity);

    ComPtr<ID2D1PathGeometry> body;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&body)) && SUCCEEDED(body->Open(&sink))) {
        sink->BeginFigure({ cx - 7.5f, cy - 2.6f }, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine({ cx - 4.2f, cy - 2.6f });
        sink->AddLine({ cx - 0.5f, cy - 6.0f });
        sink->AddLine({ cx - 0.5f, cy + 6.0f });
        sink->AddLine({ cx - 4.2f, cy + 2.6f });
        sink->AddLine({ cx - 7.5f, cy + 2.6f });
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        m_d2dContext->FillGeometry(body.Get(), iconBrush);
    }

    if (isSilent) {
        m_logoBrush->SetColor(D2D1::ColorF(0.96f, 0.34f, 0.36f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->DrawLine({ cx + 2.2f, cy - 3.2f }, { cx + 7.4f, cy + 3.2f }, m_logoBrush.Get(), 1.6f, m_roundStroke.Get());
        m_d2dContext->DrawLine({ cx + 7.4f, cy - 3.2f }, { cx + 2.2f, cy + 3.2f }, m_logoBrush.Get(), 1.6f, m_roundStroke.Get());
        return;
    }

    auto drawWave = [&](float rad) {
        ComPtr<ID2D1PathGeometry> arc;
        ComPtr<ID2D1GeometrySink> s;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&s))) {
            s->BeginFigure({ cx + 1.2f + rad * 0.45f, cy - rad * 0.72f }, D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddArc(D2D1::ArcSegment(
                { cx + 1.2f + rad * 0.45f, cy + rad * 0.72f },
                D2D1::SizeF(rad, rad), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            s->Close();
            m_d2dContext->DrawGeometry(arc.Get(), iconBrush, 1.45f, m_roundStroke.Get());
        }
    };

    if (level > 0.02f) drawWave(4.0f);
    if (level > 0.50f) drawWave(7.2f);
}

void Renderer::drawVolumeHud(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = s.height * 0.5f;

    drawSpeakerIcon(xL + 24.0f, cy, s.volumeLevel, s.volumeMuted, opacity);

    wchar_t pctBuf[16] = {};
    if (s.volumeMuted) {
        std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"Mute");
    } else {
        int pct = static_cast<int>(std::round(clampSafe(s.volumeLevel, 0.0f, 1.0f) * 100.0f));
        std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"%d%%", pct);
    }

    m_subtextBrush->SetOpacity(0.92f * opacity);
    D2D1_RECT_F pctRect = D2D1::RectF(xR - 50.0f, cy - 10.0f, xR - 14.0f, cy + 10.0f);
    m_d2dContext->DrawTextW(pctBuf, static_cast<UINT32>(std::wcslen(pctBuf)),
        m_timeRightFormat.Get(), pctRect, m_subtextBrush.Get());

    const float barLeft = xL + 42.0f;
    const float barRight = xR - 54.0f;
    const float halfH = 3.0f;
    if (barRight <= barLeft + 8.0f) return;

    D2D1_RECT_F rail = D2D1::RectF(barLeft, cy - halfH, barRight, cy + halfH);
    m_btnBgBrush->SetOpacity(0.18f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, halfH, halfH), m_btnBgBrush.Get());

    float level = s.volumeMuted ? 0.0f : clampSafe(s.volumeLevel, 0.0f, 1.0f);
    float fillRight = barLeft + (barRight - barLeft) * level;
    if (fillRight > barLeft + 1.5f) {
        D2D1_RECT_F fill = D2D1::RectF(barLeft, cy - halfH, fillRight, cy + halfH);
        auto* barBrush = s.hasMedia ? m_accentBrush.Get() : m_textBrush.Get();
        if (s.hasMedia) m_accentBrush->SetColor(m_accentColor);
        barBrush->SetOpacity(opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(fill, halfH, halfH), barBrush);
    }
}

void Renderer::drawExpandedVolumeInline(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = 189.0f;

    const float pillRight = xR - 24.0f;
    const float pillLeft = pillRight - 154.0f;
    D2D1_RECT_F pill = D2D1::RectF(pillLeft, cy - 15.0f, pillRight, cy + 15.0f);

    m_btnBgBrush->SetOpacity(0.10f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 15.0f, 15.0f), m_btnBgBrush.Get());

    drawSpeakerIcon(pillLeft + 18.0f, cy, s.volumeLevel, s.volumeMuted, opacity);

    const float barLeft = pillLeft + 34.0f;
    const float barRight = pillRight - 14.0f;
    const float halfH = 2.5f;

    D2D1_RECT_F rail = D2D1::RectF(barLeft, cy - halfH, barRight, cy + halfH);
    m_btnBgBrush->SetOpacity(0.18f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, halfH, halfH), m_btnBgBrush.Get());

    float level = s.volumeMuted ? 0.0f : clampSafe(s.volumeLevel, 0.0f, 1.0f);
    float fillRight = barLeft + (barRight - barLeft) * level;
    if (fillRight > barLeft + 1.5f) {
        m_accentBrush->SetColor(m_accentColor);
        m_accentBrush->SetOpacity(opacity);
        D2D1_RECT_F fill = D2D1::RectF(barLeft, cy - halfH, fillRight, cy + halfH);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(fill, halfH, halfH), m_accentBrush.Get());
    }
}

void Renderer::drawPrevIcon(const D2D1_RECT_F& r, float opacity) {
    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    m_textBrush->SetOpacity(opacity);

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - 7.0f, cy - 6.0f, cx - 4.5f, cy + 6.0f), 1.0f, 1.0f),
        m_textBrush.Get());

    ComPtr<ID2D1PathGeometry> tri;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&tri)) && SUCCEEDED(tri->Open(&sink))) {
        sink->BeginFigure(D2D1::Point2F(cx + 6.5f, cy - 6.0f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(cx - 3.5f, cy));
        sink->AddLine(D2D1::Point2F(cx + 6.5f, cy + 6.0f));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        m_d2dContext->FillGeometry(tri.Get(), m_textBrush.Get());
    }
}

void Renderer::drawNextIcon(const D2D1_RECT_F& r, float opacity) {
    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    m_textBrush->SetOpacity(opacity);

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx + 4.5f, cy - 6.0f, cx + 7.0f, cy + 6.0f), 1.0f, 1.0f),
        m_textBrush.Get());

    ComPtr<ID2D1PathGeometry> tri;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&tri)) && SUCCEEDED(tri->Open(&sink))) {
        sink->BeginFigure(D2D1::Point2F(cx - 6.5f, cy - 6.0f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(cx + 3.5f, cy));
        sink->AddLine(D2D1::Point2F(cx - 6.5f, cy + 6.0f));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        m_d2dContext->FillGeometry(tri.Get(), m_textBrush.Get());
    }
}

void Renderer::drawPlayPauseIcon(const D2D1_RECT_F& r, bool isPlaying, float opacity) {
    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    m_textBrush->SetOpacity(opacity);

    if (isPlaying) {
        m_d2dContext->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(cx - 5.5f, cy - 6.5f, cx - 2.0f, cy + 6.5f), 1.2f, 1.2f),
            m_textBrush.Get());
        m_d2dContext->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(cx + 2.0f, cy - 6.5f, cx + 5.5f, cy + 6.5f), 1.2f, 1.2f),
            m_textBrush.Get());
    } else {
        ComPtr<ID2D1PathGeometry> tri;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&tri)) && SUCCEEDED(tri->Open(&sink))) {
            sink->BeginFigure(D2D1::Point2F(cx - 4.5f, cy - 7.0f), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(cx + 7.0f, cy));
            sink->AddLine(D2D1::Point2F(cx - 4.5f, cy + 7.0f));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            m_d2dContext->FillGeometry(tri.Get(), m_textBrush.Get());
        }
    }
}

void Renderer::drawCompactMedia(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = s.height * 0.5f;

    float artSize = clampSafe(s.height - 14.0f, 16.0f, 28.0f);
    D2D1_RECT_F artRect = D2D1::RectF(
        xL + 14.0f, cy - artSize * 0.5f,
        xL + 14.0f + artSize, cy + artSize * 0.5f);
    drawAlbumArt(artRect, 5.0f, opacity);

    int dotCount = (s.micActive ? 1 : 0) + (s.camActive ? 1 : 0);
    float eqX = xR - 28.0f - (dotCount * 10.0f);
    if (s.width > 265.0f && !s.title.empty()) {
        m_textBrush->SetOpacity(opacity * 0.92f);
        D2D1_RECT_F titleRect = D2D1::RectF(artRect.right + 12.0f, 0.0f, eqX - 10.0f, s.height);
        drawMarqueeText(s.title, m_compactFormat.Get(), titleRect, m_textBrush.Get(), s.animTime);
    }

    drawEqualizer(eqX, cy, s.animTime, s.isPlaying, opacity);
}

void Renderer::drawExpandedMedia(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    ButtonLayout b = computeLayout(s);

    const float artSize = 64.0f;
    const float artTop = 68.0f;

    drawAmbientGlow(xL, artTop, opacity);

    drawPlayerBadge(s, b.badge, opacity);
    drawExpandedBatteryBadge(s, opacity);
    drawEqualizer(xR - 38.0f, 46.0f, s.animTime, s.isPlaying, opacity);

    D2D1_RECT_F artRect = D2D1::RectF(xL + padX, artTop, xL + padX + artSize, artTop + artSize);
    drawAlbumArt(artRect, 12.0f, opacity);

    const float textX = artRect.right + 16.0f;
    const float textRight = xR - padX;

    m_textBrush->SetOpacity(opacity);
    if (!s.title.empty()) {
        D2D1_RECT_F titleRect = D2D1::RectF(textX, artTop + 9.0f, textRight, artTop + 34.0f);
        drawMarqueeText(s.title, m_titleFormat.Get(), titleRect, m_textBrush.Get(), s.animTime);
    }

    m_subtextBrush->SetOpacity(opacity);
    if (!s.artist.empty()) {
        D2D1_RECT_F artistRect = D2D1::RectF(textX, artTop + 35.0f, textRight, artTop + 56.0f);
        m_d2dContext->DrawTextW(
            s.artist.c_str(), static_cast<UINT32>(s.artist.size()),
            m_artistFormat.Get(), artistRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    drawProgressBar(s, b.seekTrack, opacity);

    auto drawBtnBg = [&](const D2D1_RECT_F& r, MediaButton id, bool primary) {
        bool hovered = (s.hoveredButton == id);
        float alpha = primary ? (hovered ? 0.28f : 0.16f) : (hovered ? 0.20f : 0.08f);
        m_btnBgBrush->SetOpacity(alpha * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 19.0f, 19.0f), m_btnBgBrush.Get());
    };

    drawBtnBg(b.prev, MediaButton::Previous, false);
    drawBtnBg(b.playPause, MediaButton::PlayPause, true);
    drawBtnBg(b.next, MediaButton::Next, false);

    drawPrevIcon(b.prev, opacity);
    drawPlayPauseIcon(b.playPause, s.isPlaying, opacity);
    drawNextIcon(b.next, opacity);
}

void Renderer::drawBatteryIcon(float x, float cy, float level, bool charging, bool pluggedIn,
                               bool low, bool critical, float animTime, float opacity) {
    const float bodyW = 26.0f;
    const float bodyH = 13.0f;
    const float top = cy - bodyH * 0.5f;
    const float bottom = cy + bodyH * 0.5f;

    D2D1_COLOR_F fillColor = D2D1::ColorF(0.94f, 0.95f, 0.98f, 1.0f);
    if (pluggedIn || charging) {
        fillColor = D2D1::ColorF(0.20f, 0.85f, 0.45f, 1.0f);
    } else if (critical) {
        fillColor = D2D1::ColorF(0.96f, 0.28f, 0.30f, 1.0f);
    } else if (low) {
        fillColor = D2D1::ColorF(0.98f, 0.68f, 0.16f, 1.0f);
    }

    D2D1_ROUNDED_RECT shell = D2D1::RoundedRect(D2D1::RectF(x, top, x + bodyW, bottom), 3.4f, 3.4f);
    m_subtextBrush->SetOpacity(0.70f * opacity);
    m_d2dContext->DrawRoundedRectangle(shell, m_subtextBrush.Get(), 1.25f);

    D2D1_ROUNDED_RECT cap = D2D1::RoundedRect(
        D2D1::RectF(x + bodyW + 1.5f, cy - 2.6f, x + bodyW + 3.6f, cy + 2.6f), 1.0f, 1.0f);
    m_d2dContext->FillRoundedRectangle(cap, m_subtextBrush.Get());

    float clamped = clampSafe(level, 0.0f, 1.0f);
    const float innerPad = 2.2f;
    const float maxFillW = bodyW - innerPad * 2.0f;
    float fillW = std::max(clamped > 0.01f ? 2.5f : 0.0f, maxFillW * clamped);

    if (fillW > 0.5f) {
        D2D1_RECT_F fillRect = D2D1::RectF(
            x + innerPad, top + innerPad,
            x + innerPad + fillW, bottom - innerPad);
        m_logoBrush->SetColor(fillColor);
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(fillRect, 1.8f, 1.8f), m_logoBrush.Get());

        if (charging) {
            m_d2dContext->PushAxisAlignedClip(fillRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            float phase = std::fmod(animTime * 1.35f, 1.0f);
            float waveX = fillRect.left - 8.0f + (fillW + 16.0f) * phase;
            D2D1_RECT_F band = D2D1::RectF(waveX - 5.0f, fillRect.top, waveX + 5.0f, fillRect.bottom);
            m_textBrush->SetOpacity(0.38f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(band, 2.0f, 2.0f), m_textBrush.Get());
            m_d2dContext->PopAxisAlignedClip();
        }
    }

    if (charging || pluggedIn) {
        float bx = x + bodyW * 0.5f;
        ComPtr<ID2D1PathGeometry> bolt;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&bolt)) && SUCCEEDED(bolt->Open(&sink))) {
            sink->BeginFigure({ bx + 1.2f, cy - 4.6f }, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({ bx - 3.0f, cy + 0.5f });
            sink->AddLine({ bx - 0.1f, cy + 0.5f });
            sink->AddLine({ bx - 1.2f, cy + 4.6f });
            sink->AddLine({ bx + 3.0f, cy - 0.5f });
            sink->AddLine({ bx + 0.1f, cy - 0.5f });
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();

            m_fillBrush->SetOpacity(0.65f * opacity);
            m_d2dContext->DrawGeometry(bolt.Get(), m_fillBrush.Get(), 1.4f);
            m_fillBrush->SetOpacity(1.0f);

            m_textBrush->SetOpacity(opacity);
            m_d2dContext->FillGeometry(bolt.Get(), m_textBrush.Get());
        }
    }
}

void Renderer::drawBatteryHud(const NotchVisualState& s, float opacity) {
    float widthGate = clampSafe((s.width - 210.0f) / 60.0f, 0.0f, 1.0f);
    float effOpacity = opacity * widthGate;
    if (effOpacity <= 0.01f) return;

    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = s.height * 0.5f;

    std::wstring status = L"On Battery";
    D2D1_COLOR_F labelColor = D2D1::ColorF(0.95f, 0.96f, 0.98f, 1.0f);

    if (s.batteryPluggedIn) {
        status = (s.batteryPercent >= 100) ? L"Fully Charged" : L"Charging";
        labelColor = D2D1::ColorF(0.28f, 0.88f, 0.52f, 1.0f);
    } else if (s.batteryCritical) {
        status = L"Critical Battery";
        labelColor = D2D1::ColorF(0.98f, 0.36f, 0.38f, 1.0f);
    } else if (s.batteryLow) {
        status = L"Low Battery";
        labelColor = D2D1::ColorF(0.99f, 0.72f, 0.22f, 1.0f);
    }

    D2D1_RECT_F labelRect = D2D1::RectF(xL + 18.0f, 0.0f, xR - 106.0f, s.height);
    if (labelRect.right > labelRect.left + 8.0f) {
        m_logoBrush->SetColor(labelColor);
        m_logoBrush->SetOpacity(effOpacity);
        m_d2dContext->DrawTextW(
            status.c_str(), static_cast<UINT32>(status.size()),
            m_compactFormat.Get(), labelRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    wchar_t pctBuf[16] = {};
    std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"%d%%", s.batteryPercent);

    m_textBrush->SetOpacity(0.95f * effOpacity);
    D2D1_RECT_F pctRect = D2D1::RectF(xR - 98.0f, cy - 10.0f, xR - 54.0f, cy + 10.0f);
    m_d2dContext->DrawTextW(
        pctBuf, static_cast<UINT32>(std::wcslen(pctBuf)),
        m_timeRightFormat.Get(), pctRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    drawBatteryIcon(xR - 46.0f, cy, s.batteryLevel, s.batteryCharging,
                    s.batteryPluggedIn, s.batteryLow, s.batteryCritical, s.animTime, effOpacity);
}

void Renderer::drawExpandedBatteryBadge(const NotchVisualState& s, float opacity) {
    if (!s.hasBattery || s.width < 360.0f) return;

    const float cx = m_logicalWidth * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = 46.0f;

    wchar_t pctBuf[16] = {};
    std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"%d%%", s.batteryPercent);

    m_subtextBrush->SetOpacity(0.88f * opacity);
    D2D1_RECT_F pctRect = D2D1::RectF(xR - 128.0f, cy - 10.0f, xR - 86.0f, cy + 10.0f);
    m_d2dContext->DrawTextW(
        pctBuf, static_cast<UINT32>(std::wcslen(pctBuf)),
        m_timeRightFormat.Get(), pctRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    drawBatteryIcon(xR - 80.0f, cy, s.batteryLevel, s.batteryCharging,
                    s.batteryPluggedIn, s.batteryLow, s.batteryCritical, s.animTime, opacity);
}

void Renderer::drawEarbudsIcon(float cx, float cy, float opacity) {
    m_textBrush->SetOpacity(opacity);

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - 7.5f, cy - 5.5f, cx - 2.0f, cy - 0.5f), 2.5f, 2.5f),
        m_textBrush.Get());
    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - 5.0f, cy - 1.5f, cx - 2.6f, cy + 6.5f), 1.2f, 1.2f),
        m_textBrush.Get());

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx + 2.0f, cy - 5.5f, cx + 7.5f, cy - 0.5f), 2.5f, 2.5f),
        m_textBrush.Get());
    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx + 2.6f, cy - 1.5f, cx + 5.0f, cy + 6.5f), 1.2f, 1.2f),
        m_textBrush.Get());
}

void Renderer::drawHeadphonesIcon(float cx, float cy, float opacity) {
    m_textBrush->SetOpacity(opacity);

    ComPtr<ID2D1PathGeometry> arch;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&arch)) && SUCCEEDED(arch->Open(&sink))) {
        sink->BeginFigure({ cx - 6.5f, cy + 1.0f }, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(
            { cx + 6.5f, cy + 1.0f }, D2D1::SizeF(6.5f, 6.5f), 0.0f,
            D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        m_d2dContext->DrawGeometry(arch.Get(), m_textBrush.Get(), 1.6f, m_roundStroke.Get());
    }

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - 8.2f, cy - 0.5f, cx - 4.6f, cy + 6.2f), 1.8f, 1.8f),
        m_textBrush.Get());
    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx + 4.6f, cy - 0.5f, cx + 8.2f, cy + 6.2f), 1.8f, 1.8f),
        m_textBrush.Get());
}

void Renderer::drawBluetoothIcon(float cx, float cy, bool enabled, float opacity, ID2D1Brush* brush) {
    brush->SetOpacity(opacity);

    ComPtr<ID2D1PathGeometry> rune;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&rune)) && SUCCEEDED(rune->Open(&sink))) {
        sink->BeginFigure({ cx - 3.6f, cy - 3.2f }, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine({ cx + 3.6f, cy + 3.0f });
        sink->AddLine({ cx,        cy + 6.2f });
        sink->AddLine({ cx,        cy - 6.2f });
        sink->AddLine({ cx + 3.6f, cy - 3.0f });
        sink->AddLine({ cx - 3.6f, cy + 3.2f });
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        m_d2dContext->DrawGeometry(rune.Get(), brush, 1.35f, m_roundStroke.Get());
    }

    if (!enabled) {
        m_d2dContext->DrawLine(
            { cx - 5.5f, cy - 5.5f }, { cx + 5.5f, cy + 5.5f },
            brush, 1.45f, m_roundStroke.Get());
    }
}

void Renderer::drawMicIcon(float cx, float cy, float opacity, ID2D1Brush* brush) {
    brush->SetOpacity(opacity);

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - 2.3f, cy - 6.0f, cx + 2.3f, cy + 1.0f), 2.3f, 2.3f),
        brush);

    ComPtr<ID2D1PathGeometry> cradle;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&cradle)) && SUCCEEDED(cradle->Open(&sink))) {
        sink->BeginFigure({ cx - 4.5f, cy - 0.5f }, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(
            { cx + 4.5f, cy - 0.5f }, D2D1::SizeF(4.5f, 4.2f), 0.0f,
            D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        m_d2dContext->DrawGeometry(cradle.Get(), brush, 1.3f, m_roundStroke.Get());
    }

    m_d2dContext->DrawLine({ cx, cy + 3.6f }, { cx, cy + 6.0f }, brush, 1.3f, m_roundStroke.Get());
    m_d2dContext->DrawLine({ cx - 2.6f, cy + 6.0f }, { cx + 2.6f, cy + 6.0f }, brush, 1.3f, m_roundStroke.Get());
}

void Renderer::drawCamIcon(float cx, float cy, float opacity, ID2D1Brush* brush) {
    brush->SetOpacity(opacity);

    m_d2dContext->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - 6.2f, cy - 3.8f, cx + 1.8f, cy + 3.8f), 1.8f, 1.8f),
        brush);

    ComPtr<ID2D1PathGeometry> lens;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&lens)) && SUCCEEDED(lens->Open(&sink))) {
        sink->BeginFigure({ cx + 2.0f, cy - 1.3f }, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine({ cx + 6.2f, cy - 3.5f });
        sink->AddLine({ cx + 6.2f, cy + 3.5f });
        sink->AddLine({ cx + 2.0f, cy + 1.3f });
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        m_d2dContext->FillGeometry(lens.Get(), brush);
    }
}

void Renderer::drawDeviceHud(const NotchVisualState& s, float opacity) {
    float widthGate = clampSafe((s.width - 210.0f) / 60.0f, 0.0f, 1.0f);
    float effOpacity = opacity * widthGate;
    if (effOpacity <= 0.01f) return;

    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = s.height * 0.5f;

    auto measureBadgeW = [&](const std::wstring& txt, float fallback) -> float {
        ComPtr<IDWriteTextLayout> tl;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
                txt.c_str(), static_cast<UINT32>(txt.size()),
                m_badgeFormat.Get(), 140.0f, 22.0f, &tl))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(tl->GetMetrics(&m))) {
                return clampSafe(m.widthIncludingTrailingWhitespace, 18.0f, 110.0f);
            }
        }
        return fallback;
    };

    if (s.btToastActive) {
        const bool isRadioOn = (s.btToastStatus == L"On");
        D2D1_COLOR_F iconCol = s.btToastPositive
            ? D2D1::ColorF(0.26f, 0.66f, 1.00f, 1.0f)
            : D2D1::ColorF(0.62f, 0.66f, 0.74f, 1.0f);

        D2D1_COLOR_F statusCol = s.btToastPositive
            ? (isRadioOn ? D2D1::ColorF(0.26f, 0.66f, 1.00f, 1.0f)
                         : D2D1::ColorF(0.24f, 0.86f, 0.52f, 1.0f))
            : D2D1::ColorF(0.66f, 0.70f, 0.76f, 1.0f);

        m_logoBrush->SetColor(iconCol);
        m_logoBrush->SetOpacity(0.16f * effOpacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ xL + 24.0f, cy }, 11.5f, 11.5f), m_logoBrush.Get());
        drawBluetoothIcon(xL + 24.0f, cy, s.btToastPositive, effOpacity, m_logoBrush.Get());

        std::wstring st = s.btToastStatus.empty() ? L"Connected" : s.btToastStatus;
        float stW = measureBadgeW(st, 48.0f);
        float pillW = 22.0f + stW + 10.0f;
        D2D1_RECT_F pill = D2D1::RectF(xR - 14.0f - pillW, cy - 11.5f, xR - 14.0f, cy + 11.5f);

        m_logoBrush->SetColor(statusCol);
        m_logoBrush->SetOpacity(0.16f * effOpacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 11.5f, 11.5f), m_logoBrush.Get());

        m_logoBrush->SetOpacity(effOpacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ pill.left + 11.0f, cy }, 3.0f, 3.0f), m_logoBrush.Get());

        D2D1_RECT_F statusRect = D2D1::RectF(pill.left + 18.0f, pill.top, pill.right - 8.0f, pill.bottom);
        m_d2dContext->DrawTextW(
            st.c_str(), static_cast<UINT32>(st.size()),
            m_badgeFormat.Get(), statusRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        std::wstring label = s.btToastTitle.empty() ? L"Bluetooth" : s.btToastTitle;
        D2D1_RECT_F nameRect = D2D1::RectF(xL + 44.0f, 0.0f, pill.left - 10.0f, s.height);
        if (nameRect.right > nameRect.left + 8.0f) {
            m_textBrush->SetOpacity(effOpacity);
            m_d2dContext->DrawTextW(
                label.c_str(), static_cast<UINT32>(label.size()),
                m_compactFormat.Get(), nameRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        return;
    }

    if (s.audioDeviceKind == AudioDeviceKind::Earbuds) {
        drawEarbudsIcon(xL + 24.0f, cy, effOpacity);
    } else {
        drawHeadphonesIcon(xL + 24.0f, cy, effOpacity);
    }

    std::wstring st = L"Connected";
    float stW = measureBadgeW(st, 60.0f);
    float pillW = 22.0f + stW + 10.0f;
    D2D1_RECT_F pill = D2D1::RectF(xR - 14.0f - pillW, cy - 11.5f, xR - 14.0f, cy + 11.5f);

    m_logoBrush->SetColor(D2D1::ColorF(0.24f, 0.86f, 0.52f, 1.0f));
    m_logoBrush->SetOpacity(0.16f * effOpacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 11.5f, 11.5f), m_logoBrush.Get());

    m_logoBrush->SetOpacity(effOpacity);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ pill.left + 11.0f, cy }, 3.0f, 3.0f), m_logoBrush.Get());

    D2D1_RECT_F statusRect = D2D1::RectF(pill.left + 18.0f, pill.top, pill.right - 8.0f, pill.bottom);
    m_d2dContext->DrawTextW(
        st.c_str(), static_cast<UINT32>(st.size()),
        m_badgeFormat.Get(), statusRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    std::wstring label = s.audioDeviceName.empty() ? L"Audio Device" : s.audioDeviceName;
    D2D1_RECT_F nameRect = D2D1::RectF(xL + 42.0f, 0.0f, pill.left - 10.0f, s.height);
    if (nameRect.right > nameRect.left + 8.0f) {
        m_textBrush->SetOpacity(effOpacity);
        m_d2dContext->DrawTextW(
            label.c_str(), static_cast<UINT32>(label.size()),
            m_compactFormat.Get(), nameRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void Renderer::drawIdleStatusIndicators(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = s.height * 0.5f;

    float pulse = 0.62f + 0.38f * std::sin(s.animTime * 4.5f);

    if (!s.hasMedia) {
        float rightEdge = xR - 14.0f;

        if (s.micActive) {
            m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.58f, 0.08f, 1.0f));
            drawMicIcon(rightEdge - 8.0f, cy, opacity * pulse, m_logoBrush.Get());
            rightEdge -= 20.0f;
        }
        if (s.camActive) {
            m_logoBrush->SetColor(D2D1::ColorF(0.19f, 0.85f, 0.42f, 1.0f));
            drawCamIcon(rightEdge - 8.0f, cy, opacity * pulse, m_logoBrush.Get());
            rightEdge -= 22.0f;
        }
        if (s.btAvailable && s.btEnabled) {
            if (s.btBatteryPercent >= 0) {
                wchar_t btBuf[16] = {};
                std::swprintf(btBuf, ARRAYSIZE(btBuf), L"%d%%", s.btBatteryPercent);

                D2D1_COLOR_F pctCol = (s.btBatteryPercent <= 20)
                    ? D2D1::ColorF(0.98f, 0.42f, 0.36f, 1.0f)
                    : D2D1::ColorF(0.76f, 0.88f, 1.00f, 1.0f);
                m_logoBrush->SetColor(pctCol);
                m_logoBrush->SetOpacity(0.92f * opacity);
                m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                D2D1_RECT_F pctRect = D2D1::RectF(rightEdge - 32.0f, 0.0f, rightEdge, s.height);
                m_d2dContext->DrawTextW(btBuf, static_cast<UINT32>(std::wcslen(btBuf)),
                    m_badgeFormat.Get(), pctRect, m_logoBrush.Get());
                m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                rightEdge -= 34.0f;
            }

            m_logoBrush->SetColor(D2D1::ColorF(0.26f, 0.66f, 1.00f, 1.0f));
            drawBluetoothIcon(rightEdge - 9.0f, cy, true, opacity * 0.95f, m_logoBrush.Get());
            rightEdge -= 22.0f;
        }

        if (s.weather.valid) {
            wchar_t tBuf[16] = {};
            std::swprintf(tBuf, ARRAYSIZE(tBuf), L"%d\x00B0",
                          displayTemp(s.weather.currentTempC, s.useFahrenheit));

            m_textBrush->SetOpacity(0.92f * opacity);
            m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            D2D1_RECT_F tempRect = D2D1::RectF(rightEdge - 34.0f, 0.0f, rightEdge, s.height);
            m_d2dContext->DrawTextW(tBuf, static_cast<UINT32>(std::wcslen(tBuf)),
                m_compactFormat.Get(), tempRect, m_textBrush.Get());
            m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

            drawWeatherIcon(rightEdge - 38.0f, cy, 0.72f, s.weather.currentCode, s.weather.isDay, opacity * 0.95f);
            rightEdge -= 52.0f;
        }

        // Left-aligned: active Focus timer pill takes priority when running/paused
        if (s.pomodoro.isActive) {
            D2D1_COLOR_F pCol = pomodoroAccentColor(s.pomodoro);
            float dotAlpha = s.pomodoro.isRunning ? (opacity * pulse) : (opacity * 0.55f);

            D2D1_RECT_F pill = D2D1::RectF(xL + 12.0f, cy - 10.5f, xL + 78.0f, cy + 10.5f);
            m_logoBrush->SetColor(pCol);
            m_logoBrush->SetOpacity(0.18f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 10.5f, 10.5f), m_logoBrush.Get());

            m_logoBrush->SetOpacity(dotAlpha);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ pill.left + 10.0f, cy }, 3.2f, 3.2f), m_logoBrush.Get());

            m_logoBrush->SetOpacity(0.96f * opacity);
            D2D1_RECT_F tRect = D2D1::RectF(pill.left + 17.0f, pill.top, pill.right - 6.0f, pill.bottom);
            m_d2dContext->DrawTextW(s.pomodoro.timeLabel.c_str(),
                static_cast<UINT32>(s.pomodoro.timeLabel.size()),
                m_badgeFormat.Get(), tRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        } else if (s.calendarEnabled && s.calendar.hasUpcoming &&
                   (s.calendar.nextEvent.isLive || s.calendar.nextEvent.minutesUntilStart <= 60)) {
            const auto& ev = s.calendar.nextEvent;
            D2D1_COLOR_F cCol = ev.isLive
                ? D2D1::ColorF(0.24f, 0.86f, 0.56f, 1.0f)
                : (ev.minutesUntilStart <= 5
                    ? D2D1::ColorF(1.00f, 0.68f, 0.20f, 1.0f)
                    : D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f));

            float pillRight = std::min(xL + 98.0f, rightEdge - 6.0f);
            if (pillRight > xL + 46.0f) {
                D2D1_RECT_F pill = D2D1::RectF(xL + 12.0f, cy - 10.5f, pillRight, cy + 10.5f);
                m_logoBrush->SetColor(cCol);
                m_logoBrush->SetOpacity(0.18f * opacity);
                m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 10.5f, 10.5f), m_logoBrush.Get());

                m_logoBrush->SetOpacity((ev.isLive || ev.minutesUntilStart <= 5) ? (opacity * pulse) : (0.92f * opacity));
                m_d2dContext->FillEllipse(D2D1::Ellipse({ pill.left + 10.0f, cy }, 3.2f, 3.2f), m_logoBrush.Get());

                m_logoBrush->SetOpacity(0.96f * opacity);
                D2D1_RECT_F tRect = D2D1::RectF(pill.left + 17.0f, pill.top, pill.right - 6.0f, pill.bottom);
                m_d2dContext->DrawTextW(ev.countdownLabel.c_str(),
                    static_cast<UINT32>(ev.countdownLabel.size()),
                    m_badgeFormat.Get(), tRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        } else if (s.audioDeviceConnected) {
            if (s.audioDeviceKind == AudioDeviceKind::Earbuds) {
                drawEarbudsIcon(xL + 22.0f, cy, opacity * 0.92f);
            } else {
                drawHeadphonesIcon(xL + 22.0f, cy, opacity * 0.92f);
            }

            if (s.width > 235.0f && !s.audioDeviceName.empty()) {
                D2D1_RECT_F nameRect = D2D1::RectF(xL + 38.0f, 0.0f, rightEdge - 8.0f, s.height);
                if (nameRect.right > nameRect.left + 12.0f) {
                    m_subtextBrush->SetOpacity(0.90f * opacity);
                    m_d2dContext->DrawTextW(
                        s.audioDeviceName.c_str(), static_cast<UINT32>(s.audioDeviceName.size()),
                        m_compactFormat.Get(), nameRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
        } else if (s.camActive && s.width > 220.0f) {
            std::wstring camText = s.camAppName.empty() ? L"Cam On" : s.camAppName;
            D2D1_RECT_F labelRect = D2D1::RectF(xL + 18.0f, 0.0f, rightEdge - 8.0f, s.height);
            if (labelRect.right > labelRect.left + 12.0f) {
                m_logoBrush->SetColor(D2D1::ColorF(0.28f, 0.88f, 0.50f, 1.0f));
                m_logoBrush->SetOpacity(0.92f * opacity);
                m_d2dContext->DrawTextW(
                    camText.c_str(), static_cast<UINT32>(camText.size()),
                    m_compactFormat.Get(), labelRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        } else if (s.weather.valid && s.width > 235.0f && !s.weather.conditionText.empty()) {
            D2D1_RECT_F condRect = D2D1::RectF(xL + 18.0f, 0.0f, rightEdge - 8.0f, s.height);
            if (condRect.right > condRect.left + 12.0f) {
                m_subtextBrush->SetOpacity(0.88f * opacity);
                m_d2dContext->DrawTextW(
                    s.weather.conditionText.c_str(), static_cast<UINT32>(s.weather.conditionText.size()),
                    m_compactFormat.Get(), condRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    } else {
        // When media is playing in Idle mode (not Peek), show compact countdown pill centered
        if (s.pomodoro.isActive && s.width <= 265.0f) {
            D2D1_COLOR_F pCol = pomodoroAccentColor(s.pomodoro);
            D2D1_RECT_F pill = D2D1::RectF(cx - 32.0f, cy - 9.5f, cx + 32.0f, cy + 9.5f);
            m_logoBrush->SetColor(pCol);
            m_logoBrush->SetOpacity(0.18f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 9.5f, 9.5f), m_logoBrush.Get());

            m_logoBrush->SetOpacity(s.pomodoro.isRunning ? (opacity * pulse) : (opacity * 0.55f));
            m_d2dContext->FillEllipse(D2D1::Ellipse({ pill.left + 9.0f, cy }, 2.8f, 2.8f), m_logoBrush.Get());

            m_logoBrush->SetOpacity(0.96f * opacity);
            D2D1_RECT_F tRect = D2D1::RectF(pill.left + 15.0f, pill.top, pill.right - 4.0f, pill.bottom);
            m_d2dContext->DrawTextW(s.pomodoro.timeLabel.c_str(),
                static_cast<UINT32>(s.pomodoro.timeLabel.size()),
                m_badgeFormat.Get(), tRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        } else if (s.calendarEnabled && s.calendar.hasUpcoming && s.width <= 265.0f &&
                   (s.calendar.nextEvent.isLive || s.calendar.nextEvent.minutesUntilStart <= 60)) {
            const auto& ev = s.calendar.nextEvent;
            D2D1_COLOR_F cCol = ev.isLive
                ? D2D1::ColorF(0.24f, 0.86f, 0.56f, 1.0f)
                : (ev.minutesUntilStart <= 5
                    ? D2D1::ColorF(1.00f, 0.68f, 0.20f, 1.0f)
                    : D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f));

            D2D1_RECT_F pill = D2D1::RectF(cx - 34.0f, cy - 9.5f, cx + 34.0f, cy + 9.5f);
            m_logoBrush->SetColor(cCol);
            m_logoBrush->SetOpacity(0.18f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 9.5f, 9.5f), m_logoBrush.Get());

            m_logoBrush->SetOpacity(0.95f * opacity);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ pill.left + 9.0f, cy }, 2.8f, 2.8f), m_logoBrush.Get());

            std::wstring shortLbl = ev.isLive ? L"Now" : ev.countdownLabel;
            D2D1_RECT_F tRect = D2D1::RectF(pill.left + 15.0f, pill.top, pill.right - 4.0f, pill.bottom);
            m_d2dContext->DrawTextW(shortLbl.c_str(), static_cast<UINT32>(shortLbl.size()),
                m_badgeFormat.Get(), tRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        float dotX = xR - 13.0f;
        if (s.micActive) {
            m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.58f, 0.08f, 1.0f));
            m_logoBrush->SetOpacity(opacity * pulse);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ dotX, cy }, 3.4f, 3.4f), m_logoBrush.Get());
            dotX -= 10.0f;
        }
        if (s.camActive) {
            m_logoBrush->SetColor(D2D1::ColorF(0.19f, 0.85f, 0.42f, 1.0f));
            m_logoBrush->SetOpacity(opacity * pulse);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ dotX, cy }, 3.4f, 3.4f), m_logoBrush.Get());
        }
    }
}

void Renderer::drawExpandedStatusPills(const NotchVisualState& s, float opacity) {
    const bool showBtPill = (s.btAvailable && s.btEnabled);
    if (!s.audioDeviceConnected && !s.micActive && !s.camActive && !showBtPill) return;

    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float cy = 189.0f;
    const float minLeftLimit = s.hasMedia ? (xL + 176.0f) : (xL + 24.0f);
    float cursorRight = xR - 24.0f;

    float pulse = 0.72f + 0.28f * std::sin(s.animTime * 4.5f);

    if (s.camActive) {
        std::wstring camLabel = s.camAppName.empty() ? L"Cam On" : s.camAppName;
        float textW = 48.0f;
        ComPtr<IDWriteTextLayout> tl;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
                camLabel.c_str(), static_cast<UINT32>(camLabel.size()),
                m_badgeFormat.Get(), 100.0f, 24.0f, &tl))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(tl->GetMetrics(&m))) {
                textW = std::min(m.widthIncludingTrailingWhitespace, 86.0f);
            }
        }

        float pillW = 28.0f + textW + 10.0f;
        D2D1_RECT_F pill = D2D1::RectF(cursorRight - pillW, cy - 13.0f, cursorRight, cy + 13.0f);

        m_logoBrush->SetColor(D2D1::ColorF(0.19f, 0.85f, 0.42f, 1.0f));
        m_logoBrush->SetOpacity(0.18f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 13.0f, 13.0f), m_logoBrush.Get());

        drawCamIcon(pill.left + 14.0f, cy, opacity * pulse, m_logoBrush.Get());

        m_logoBrush->SetOpacity(0.98f * opacity);
        D2D1_RECT_F textRect = D2D1::RectF(pill.left + 26.0f, pill.top, pill.right - 8.0f, pill.bottom);
        m_d2dContext->DrawTextW(
            camLabel.c_str(), static_cast<UINT32>(camLabel.size()),
            m_badgeFormat.Get(), textRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        cursorRight = pill.left - 8.0f;
    }

    if (s.micActive && cursorRight - 72.0f > minLeftLimit) {
        std::wstring micLabel = s.micAppName.empty() ? L"Mic" : s.micAppName;
        float maxW = s.camActive ? 74.0f : 96.0f;
        float textW = 44.0f;
        ComPtr<IDWriteTextLayout> tl;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
                micLabel.c_str(), static_cast<UINT32>(micLabel.size()),
                m_badgeFormat.Get(), maxW + 12.0f, 24.0f, &tl))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(tl->GetMetrics(&m))) {
                textW = std::min(m.widthIncludingTrailingWhitespace, maxW);
            }
        }

        float pillW = 26.0f + textW + 10.0f;
        D2D1_RECT_F pill = D2D1::RectF(cursorRight - pillW, cy - 13.0f, cursorRight, cy + 13.0f);

        m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.55f, 0.06f, 1.0f));
        m_logoBrush->SetOpacity(0.18f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 13.0f, 13.0f), m_logoBrush.Get());

        drawMicIcon(pill.left + 13.0f, cy, opacity * pulse, m_logoBrush.Get());

        m_logoBrush->SetOpacity(0.98f * opacity);
        D2D1_RECT_F textRect = D2D1::RectF(pill.left + 23.0f, pill.top, pill.right - 8.0f, pill.bottom);
        m_d2dContext->DrawTextW(
            micLabel.c_str(), static_cast<UINT32>(micLabel.size()),
            m_badgeFormat.Get(), textRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        cursorRight = pill.left - 8.0f;
    }

    if (showBtPill && cursorRight - 64.0f > minLeftLimit) {
        std::wstring btLabel = L"Bluetooth";
        if (s.btBatteryPercent >= 0) {
            wchar_t bBuf[96] = {};
            if (!s.btBatteryDevice.empty() && !s.audioDeviceConnected) {
                std::swprintf(bBuf, ARRAYSIZE(bBuf), L"%s \x2022 %d%%", s.btBatteryDevice.c_str(), s.btBatteryPercent);
            } else {
                std::swprintf(bBuf, ARRAYSIZE(bBuf), L"%d%%", s.btBatteryPercent);
            }
            btLabel = bBuf;
        }

        float maxW = s.audioDeviceConnected ? 76.0f : 140.0f;
        float textW = 48.0f;
        ComPtr<IDWriteTextLayout> tl;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
                btLabel.c_str(), static_cast<UINT32>(btLabel.size()),
                m_badgeFormat.Get(), maxW + 12.0f, 24.0f, &tl))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(tl->GetMetrics(&m))) {
                textW = std::min(m.widthIncludingTrailingWhitespace, maxW);
            }
        }

        float pillW = 26.0f + textW + 10.0f;
        D2D1_RECT_F pill = D2D1::RectF(cursorRight - pillW, cy - 13.0f, cursorRight, cy + 13.0f);

        m_logoBrush->SetColor(D2D1::ColorF(0.26f, 0.66f, 1.00f, 1.0f));
        m_logoBrush->SetOpacity(0.18f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 13.0f, 13.0f), m_logoBrush.Get());

        drawBluetoothIcon(pill.left + 13.0f, cy, true, opacity * 0.96f, m_logoBrush.Get());

        m_logoBrush->SetOpacity(0.96f * opacity);
        D2D1_RECT_F textRect = D2D1::RectF(pill.left + 24.0f, pill.top, pill.right - 8.0f, pill.bottom);
        m_d2dContext->DrawTextW(
            btLabel.c_str(), static_cast<UINT32>(btLabel.size()),
            m_badgeFormat.Get(), textRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        cursorRight = pill.left - 8.0f;
    }

    if (s.audioDeviceConnected && cursorRight - 76.0f > minLeftLimit) {
        std::wstring devLabel = s.audioDeviceName.empty() ? L"Headphones" : s.audioDeviceName;
        float availTextW = clampSafe((cursorRight - minLeftLimit) - 38.0f, 36.0f, 138.0f);
        float textW = 54.0f;
        ComPtr<IDWriteTextLayout> tl;
        if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(
                devLabel.c_str(), static_cast<UINT32>(devLabel.size()),
                m_badgeFormat.Get(), availTextW + 16.0f, 24.0f, &tl))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(tl->GetMetrics(&m))) {
                textW = std::min(m.widthIncludingTrailingWhitespace, availTextW);
            }
        }

        float pillW = 28.0f + textW + 10.0f;
        D2D1_RECT_F pill = D2D1::RectF(cursorRight - pillW, cy - 13.0f, cursorRight, cy + 13.0f);

        m_btnBgBrush->SetOpacity(0.11f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 13.0f, 13.0f), m_btnBgBrush.Get());

        if (s.audioDeviceKind == AudioDeviceKind::Earbuds) {
            drawEarbudsIcon(pill.left + 14.0f, cy, opacity * 0.92f);
        } else {
            drawHeadphonesIcon(pill.left + 14.0f, cy, opacity * 0.92f);
        }

        m_subtextBrush->SetOpacity(0.92f * opacity);
        D2D1_RECT_F textRect = D2D1::RectF(pill.left + 26.0f, pill.top, pill.right - 8.0f, pill.bottom);
        m_d2dContext->DrawTextW(
            devLabel.c_str(), static_cast<UINT32>(devLabel.size()),
            m_badgeFormat.Get(), textRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void Renderer::drawTabBar(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float pillW = 52.0f;
    const float pillH = 20.0f;
    const float gap = 3.0f;
    const float totalW = pillW * 7.0f + gap * 6.0f;
    const float startX = cx - totalW * 0.5f;
    const float topY = 8.0f;

    D2D1_RECT_F outer = D2D1::RectF(startX - 3.0f, topY - 2.0f, startX + totalW + 3.0f, topY + pillH + 2.0f);
    m_btnBgBrush->SetOpacity(0.08f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(outer, 12.0f, 12.0f), m_btnBgBrush.Get());

    float slideX = startX + clampSafe(s.tabSlide, 0.0f, 6.0f) * (pillW + gap);
    D2D1_RECT_F activeRect = D2D1::RectF(slideX, topY, slideX + pillW, topY + pillH);
    m_btnBgBrush->SetOpacity(0.22f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(activeRect, 10.0f, 10.0f), m_btnBgBrush.Get());

    const wchar_t* labels[7] = { L"Media", L"Weather", L"Mixer", L"Chikoo", L"Focus", L"Clips", L"Cal" };
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    for (int i = 0; i < 7; ++i) {
        float left = startX + i * (pillW + gap);
        D2D1_RECT_F r = D2D1::RectF(left, topY, left + pillW, topY + pillH);
        bool selected = (std::fabs(s.tabSlide - static_cast<float>(i)) < 0.5f);
        auto* brush = selected ? m_textBrush.Get() : m_subtextBrush.Get();
        brush->SetOpacity((selected ? 0.96f : 0.72f) * opacity);
        m_d2dContext->DrawTextW(labels[i], static_cast<UINT32>(std::wcslen(labels[i])),
            m_badgeFormat.Get(), r, brush);
    }
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

void Renderer::drawSettingsGear(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float gx = xR - 30.0f;
    const float gy = 18.0f;

    m_btnBgBrush->SetOpacity(0.10f * opacity);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ gx, gy }, 10.5f, 10.5f), m_btnBgBrush.Get());

    m_subtextBrush->SetOpacity(0.88f * opacity);
    m_d2dContext->DrawEllipse(D2D1::Ellipse({ gx, gy }, 3.4f, 3.4f), m_subtextBrush.Get(), 1.3f);

    for (int i = 0; i < 6; ++i) {
        float a = i * 1.0471975f;
        m_d2dContext->DrawLine(
            { gx + std::cos(a) * 4.4f, gy + std::sin(a) * 4.4f },
            { gx + std::cos(a) * 6.2f, gy + std::sin(a) * 6.2f },
            m_subtextBrush.Get(), 1.5f, m_roundStroke.Get());
    }
}

void Renderer::drawWeatherIcon(float cx, float cy, float scale, int wmoCode, bool isDay, float opacity) {
    bool isRain  = (wmoCode >= 51 && wmoCode <= 67) || (wmoCode >= 80 && wmoCode <= 82);
    bool isStorm = (wmoCode >= 95);
    bool isSnow  = (wmoCode >= 71 && wmoCode <= 77) || (wmoCode >= 85 && wmoCode <= 86);
    bool isCloud = (wmoCode >= 2);

    if (wmoCode <= 1) {
        if (isDay) {
            m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.78f, 0.20f, 1.0f));
            m_logoBrush->SetOpacity(opacity);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, 6.0f * scale, 6.0f * scale), m_logoBrush.Get());
            for (int i = 0; i < 8; ++i) {
                float a = i * 0.785398f;
                float r1 = 8.2f * scale, r2 = 10.6f * scale;
                m_d2dContext->DrawLine(
                    { cx + std::cos(a) * r1, cy + std::sin(a) * r1 },
                    { cx + std::cos(a) * r2, cy + std::sin(a) * r2 },
                    m_logoBrush.Get(), 1.5f * scale, m_roundStroke.Get());
            }
        } else {
            m_logoBrush->SetColor(D2D1::ColorF(0.76f, 0.84f, 1.00f, 1.0f));
            m_logoBrush->SetOpacity(opacity);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, 7.0f * scale, 7.0f * scale), m_logoBrush.Get());
            m_fillBrush->SetOpacity(opacity);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ cx + 3.2f * scale, cy - 2.2f * scale }, 5.6f * scale, 5.6f * scale), m_fillBrush.Get());
            m_fillBrush->SetOpacity(1.0f);
        }
        return;
    }

    if (wmoCode == 2 && isDay) {
        m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.78f, 0.20f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx + 4.5f * scale, cy - 4.2f * scale }, 4.6f * scale, 4.6f * scale), m_logoBrush.Get());
    }

    if (isCloud) {
        m_textBrush->SetOpacity(0.92f * opacity);
        float baseY = (isRain || isStorm || isSnow) ? (cy - 1.5f * scale) : (cy + 1.5f * scale);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx - 4.0f * scale, baseY }, 4.6f * scale, 4.2f * scale), m_textBrush.Get());
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx + 0.5f * scale, baseY - 2.4f * scale }, 5.5f * scale, 5.0f * scale), m_textBrush.Get());
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx + 5.2f * scale, baseY + 0.4f * scale }, 4.2f * scale, 3.8f * scale), m_textBrush.Get());
        m_d2dContext->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(cx - 8.4f * scale, baseY - 1.0f * scale, cx + 9.2f * scale, baseY + 4.2f * scale), 2.5f * scale, 2.5f * scale),
            m_textBrush.Get());
    }

    if (isRain || isStorm) {
        m_logoBrush->SetColor(isStorm ? D2D1::ColorF(1.00f, 0.80f, 0.22f, 1.0f)
                                      : D2D1::ColorF(0.36f, 0.74f, 1.00f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        for (int i = -1; i <= 1; ++i) {
            float rx = cx + i * 4.4f * scale;
            m_d2dContext->DrawLine(
                { rx, cy + 4.8f * scale }, { rx - 1.4f * scale, cy + 8.6f * scale },
                m_logoBrush.Get(), 1.5f * scale, m_roundStroke.Get());
        }
    } else if (isSnow) {
        m_logoBrush->SetColor(D2D1::ColorF(0.84f, 0.94f, 1.00f, 1.0f));
        m_logoBrush->SetOpacity(opacity);
        for (int i = -1; i <= 1; ++i) {
            m_d2dContext->FillEllipse(
                D2D1::Ellipse({ cx + i * 4.5f * scale, cy + 6.8f * scale }, 1.4f * scale, 1.4f * scale),
                m_logoBrush.Get());
        }
    }
}

void Renderer::drawExpandedEmptyMedia(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;

    SYSTEMTIME st = {};
    GetLocalTime(&st);
    int h = st.wHour % 12;
    if (h == 0) h = 12;
    wchar_t timeBuf[32] = {};
    std::swprintf(timeBuf, ARRAYSIZE(timeBuf), L"%d:%02d %s", h, st.wMinute, (st.wHour < 12) ? L"AM" : L"PM");

    m_textBrush->SetOpacity(0.95f * opacity);
    m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    D2D1_RECT_F timeRect = D2D1::RectF(xL + 24.0f, 82.0f, xR - 24.0f, 114.0f);
    m_d2dContext->DrawTextW(timeBuf, static_cast<UINT32>(std::wcslen(timeBuf)),
        m_titleFormat.Get(), timeRect, m_textBrush.Get());
    m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    m_subtextBrush->SetOpacity(0.75f * opacity);
    m_artistFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    D2D1_RECT_F hintRect = D2D1::RectF(xL + 24.0f, 116.0f, xR - 24.0f, 140.0f);
    const wchar_t* hint = L"Nothing Playing  \x2022  Swipe for Weather, Mixer, Focus, Clips & Cal";
    m_d2dContext->DrawTextW(hint, static_cast<UINT32>(std::wcslen(hint)),
        m_artistFormat.Get(), hintRect, m_subtextBrush.Get());
    m_artistFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    drawExpandedBatteryBadge(s, opacity);
}

void Renderer::drawExpandedWeather(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    if (!s.weather.valid) {
        const wchar_t* msg = s.weather.isLoading ? L"Loading Weather..." : L"Weather Disabled / Unavailable";
        m_subtextBrush->SetOpacity(0.85f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F r = D2D1::RectF(xL + padX, 86.0f, xR - padX, 146.0f);
        m_d2dContext->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)),
            m_compactFormat.Get(), r, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        return;
    }

    drawWeatherIcon(xL + padX + 18.0f, 68.0f, 1.45f, s.weather.currentCode, s.weather.isDay, opacity);

    wchar_t curTempBuf[16] = {};
    std::swprintf(curTempBuf, ARRAYSIZE(curTempBuf), L"%d\x00B0",
                  displayTemp(s.weather.currentTempC, s.useFahrenheit));
    m_textBrush->SetOpacity(opacity);
    D2D1_RECT_F tempRect = D2D1::RectF(xL + padX + 46.0f, 44.0f, xL + padX + 126.0f, 74.0f);
    m_d2dContext->DrawTextW(curTempBuf, static_cast<UINT32>(std::wcslen(curTempBuf)),
        m_titleFormat.Get(), tempRect, m_textBrush.Get());

    m_subtextBrush->SetOpacity(0.90f * opacity);
    D2D1_RECT_F condRect = D2D1::RectF(xL + padX + 46.0f, 70.0f, cx + 40.0f, 92.0f);
    m_d2dContext->DrawTextW(s.weather.conditionText.c_str(),
        static_cast<UINT32>(s.weather.conditionText.size()),
        m_artistFormat.Get(), condRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    m_textBrush->SetOpacity(0.92f * opacity);
    D2D1_RECT_F cityRect = D2D1::RectF(cx, 48.0f, xR - padX, 68.0f);
    m_d2dContext->DrawTextW(s.weather.city.c_str(), static_cast<UINT32>(s.weather.city.size()),
        m_timeRightFormat.Get(), cityRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    m_subtextBrush->SetOpacity(0.75f * opacity);
    D2D1_RECT_F subRect = D2D1::RectF(cx, 68.0f, xR - padX, 86.0f);
    m_d2dContext->DrawTextW(L"Next 6 Hours", 12, m_timeRightFormat.Get(), subRect, m_subtextBrush.Get());

    const int n = std::min<int>(static_cast<int>(s.weather.nextHours.size()), 6);
    if (n <= 0) return;

    const float gap = 8.0f;
    const float availW = (xR - padX) - (xL + padX);
    const float cardW = (availW - gap * (n - 1)) / static_cast<float>(n);
    const float cardTop = 104.0f;
    const float cardBot = 206.0f;

    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

    for (int i = 0; i < n; ++i) {
        const auto& pt = s.weather.nextHours[i];
        float left = xL + padX + i * (cardW + gap);
        D2D1_RECT_F card = D2D1::RectF(left, cardTop, left + cardW, cardBot);

        m_btnBgBrush->SetOpacity(0.09f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(card, 12.0f, 12.0f), m_btnBgBrush.Get());

        m_subtextBrush->SetOpacity(0.85f * opacity);
        D2D1_RECT_F hrRect = D2D1::RectF(left, cardTop + 8.0f, left + cardW, cardTop + 26.0f);
        m_d2dContext->DrawTextW(pt.hourLabel.c_str(), static_cast<UINT32>(pt.hourLabel.size()),
            m_badgeFormat.Get(), hrRect, m_subtextBrush.Get());

        drawWeatherIcon(left + cardW * 0.5f, cardTop + 52.0f, 0.92f, pt.weatherCode, true, opacity);

        wchar_t tBuf[16] = {};
        std::swprintf(tBuf, ARRAYSIZE(tBuf), L"%d\x00B0", displayTemp(pt.tempC, s.useFahrenheit));
        m_textBrush->SetOpacity(0.95f * opacity);
        D2D1_RECT_F tRect = D2D1::RectF(left, cardBot - 28.0f, left + cardW, cardBot - 6.0f);
        m_d2dContext->DrawTextW(tBuf, static_cast<UINT32>(std::wcslen(tBuf)),
            m_compactFormat.Get(), tRect, m_textBrush.Get());
    }

    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

void Renderer::drawExpandedMixer(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    m_subtextBrush->SetOpacity(0.80f * opacity);
    D2D1_RECT_F hdrRect = D2D1::RectF(xL + padX, 40.0f, xR - padX, 58.0f);
    m_d2dContext->DrawTextW(L"App Volume Mixer", 16, m_badgeFormat.Get(), hdrRect, m_subtextBrush.Get());

    if (s.mixerApps.empty()) {
        m_subtextBrush->SetOpacity(0.75f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F r = D2D1::RectF(xL + padX, 90.0f, xR - padX, 150.0f);
        m_d2dContext->DrawTextW(L"No active audio apps", 20, m_compactFormat.Get(), r, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        return;
    }

    const float startY = 66.0f;
    const float rowH = 34.0f;
    const float trackLeft = xL + padX + 126.0f;
    const float trackRight = xR - padX - 42.0f;

    for (int i = 0; i < static_cast<int>(s.mixerApps.size()) && i < 4; ++i) {
        const auto& app = s.mixerApps[i];
        float top = startY + i * rowH;
        float cy = top + 16.0f;

        D2D1_RECT_F rowBg = D2D1::RectF(xL + padX, top + 1.0f, xR - padX, top + rowH - 3.0f);
        m_btnBgBrush->SetOpacity((s.draggingMixerRow == i ? 0.14f : 0.07f) * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rowBg, 10.0f, 10.0f), m_btnBgBrush.Get());

        drawSpeakerIcon(xL + padX + 15.0f, cy, app.volume, app.muted, opacity);

        float nameLeft = xL + padX + 32.0f;
        if (app.isActive) {
            m_logoBrush->SetColor(D2D1::ColorF(0.24f, 0.86f, 0.52f, 1.0f));
            m_logoBrush->SetOpacity(opacity);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ nameLeft + 2.0f, cy }, 2.6f, 2.6f), m_logoBrush.Get());
            nameLeft += 10.0f;
        }

        m_textBrush->SetOpacity((app.muted ? 0.55f : 0.94f) * opacity);
        D2D1_RECT_F nameRect = D2D1::RectF(nameLeft, top + 2.0f, trackLeft - 10.0f, top + rowH - 2.0f);
        m_d2dContext->DrawTextW(app.appName.c_str(), static_cast<UINT32>(app.appName.size()),
            m_badgeFormat.Get(), nameRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        const float halfH = (s.draggingMixerRow == i) ? 3.2f : 2.4f;
        D2D1_RECT_F rail = D2D1::RectF(trackLeft, cy - halfH, trackRight, cy + halfH);
        m_btnBgBrush->SetOpacity(0.18f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, halfH, halfH), m_btnBgBrush.Get());

        float lvl = app.muted ? 0.0f : clampSafe(app.volume, 0.0f, 1.0f);
        float fillR = trackLeft + (trackRight - trackLeft) * lvl;
        if (fillR > trackLeft + 1.5f) {
            m_accentBrush->SetColor(m_accentColor);
            m_accentBrush->SetOpacity(opacity);
            D2D1_RECT_F fill = D2D1::RectF(trackLeft, cy - halfH, fillR, cy + halfH);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(fill, halfH, halfH), m_accentBrush.Get());
        }

        m_textBrush->SetOpacity(opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ fillR, cy },
            (s.draggingMixerRow == i) ? 5.2f : 4.0f,
            (s.draggingMixerRow == i) ? 5.2f : 4.0f), m_textBrush.Get());

        wchar_t pctBuf[16] = {};
        if (app.muted) {
            std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"Mute");
        } else {
            std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"%d%%", static_cast<int>(std::round(lvl * 100.0f)));
        }
        m_subtextBrush->SetOpacity(0.85f * opacity);
        D2D1_RECT_F pctRect = D2D1::RectF(trackRight + 4.0f, cy - 9.0f, xR - padX - 6.0f, cy + 9.0f);
        m_d2dContext->DrawTextW(pctBuf, static_cast<UINT32>(std::wcslen(pctBuf)),
            m_timeRightFormat.Get(), pctRect, m_subtextBrush.Get());
    }
}

void Renderer::drawKeycapGraphic(float cx, float cy, float size, float press,
                                 const std::wstring& legend, D2D1_COLOR_F glowColor, float opacity) {
    float p = clampSafe(press, 0.0f, 1.0f);
    float half = size * 0.5f;
    float rad = size * 0.22f;
    float depth = size * 0.12f;
    float pressShift = depth * 0.75f * p;

    D2D1_RECT_F baseRect = D2D1::RectF(cx - half, cy - half + depth, cx + half, cy + half + depth);
    m_logoBrush->SetColor(glowColor);
    m_logoBrush->SetOpacity((0.20f + 0.35f * p) * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(baseRect, rad, rad), m_logoBrush.Get());

    D2D1_RECT_F topRect = D2D1::RectF(cx - half, cy - half + pressShift, cx + half, cy + half + pressShift);
    m_btnBgBrush->SetOpacity((0.18f + 0.14f * p) * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(topRect, rad, rad), m_btnBgBrush.Get());

    float inset = size * 0.11f;
    D2D1_RECT_F dishRect = D2D1::RectF(topRect.left + inset, topRect.top + inset * 0.75f,
                                       topRect.right - inset, topRect.bottom - inset * 1.15f);
    m_fillBrush->SetOpacity(0.55f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(dishRect, rad * 0.72f, rad * 0.72f), m_fillBrush.Get());
    m_fillBrush->SetOpacity(1.0f);

    m_logoBrush->SetColor(glowColor);
    m_logoBrush->SetOpacity((0.45f + 0.50f * p) * opacity);
    m_d2dContext->DrawRoundedRectangle(
        D2D1::RoundedRect(topRect, rad, rad), m_logoBrush.Get(), size > 40.0f ? 1.5f : 1.1f);

    std::wstring text = legend.empty() ? L"WPM" : legend;
    auto* fmt = (size > 40.0f && text.size() == 1) ? m_titleFormat.Get() : m_badgeFormat.Get();
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    m_textBrush->SetOpacity(opacity);
    m_d2dContext->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()),
        fmt, dishRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    if (fmt == m_titleFormat.Get()) {
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }
}

void Renderer::drawExpandedChikoo(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    D2D1_COLOR_F speedColor = chikooSpeedColor(s.chikoo.wpm);

    m_subtextBrush->SetOpacity(0.82f * opacity);
    D2D1_RECT_F hdrRect = D2D1::RectF(xL + padX, 40.0f, cx, 58.0f);
    const wchar_t* hdr = L"Chikoo  \x2022  Typing Speed";
    m_d2dContext->DrawTextW(hdr, static_cast<UINT32>(std::wcslen(hdr)),
        m_badgeFormat.Get(), hdrRect, m_subtextBrush.Get());

    D2D1_RECT_F resetRect = D2D1::RectF(xR - 78.0f, 38.0f, xR - padX, 60.0f);
    m_btnBgBrush->SetOpacity(0.12f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(resetRect, 10.0f, 10.0f), m_btnBgBrush.Get());
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_subtextBrush->SetOpacity(0.92f * opacity);
    m_d2dContext->DrawTextW(L"Reset", 5, m_badgeFormat.Get(), resetRect, m_subtextBrush.Get());
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    std::wstring legend = s.chikoo.lastKey.empty() ? L"TYPE" : s.chikoo.lastKey;
    drawKeycapGraphic(xL + padX + 50.0f, 124.0f, 84.0f, s.keycapPress, legend, speedColor, opacity);

    const float statsLeft = xL + padX + 112.0f;

    wchar_t wpmBuf[32] = {};
    std::swprintf(wpmBuf, ARRAYSIZE(wpmBuf), L"%d WPM", static_cast<int>(std::round(s.chikoo.wpm)));
    m_logoBrush->SetColor(speedColor);
    m_logoBrush->SetOpacity(opacity);
    D2D1_RECT_F wpmRect = D2D1::RectF(statsLeft, 68.0f, xR - padX, 96.0f);
    m_d2dContext->DrawTextW(wpmBuf, static_cast<UINT32>(std::wcslen(wpmBuf)),
        m_titleFormat.Get(), wpmRect, m_logoBrush.Get());

    wchar_t subBuf[96] = {};
    std::swprintf(subBuf, ARRAYSIZE(subBuf), L"%.1f kps   \x2022   Peak %d   \x2022   %llu keys",
                  s.chikoo.kps,
                  static_cast<int>(std::round(s.chikoo.peakWpm)),
                  static_cast<unsigned long long>(s.chikoo.totalKeys));
    m_subtextBrush->SetOpacity(0.88f * opacity);
    D2D1_RECT_F subRect = D2D1::RectF(statsLeft, 98.0f, xR - padX, 118.0f);
    m_d2dContext->DrawTextW(subBuf, static_cast<UINT32>(std::wcslen(subBuf)),
        m_badgeFormat.Get(), subRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    D2D1_RECT_F graphBox = D2D1::RectF(statsLeft, 128.0f, xR - padX, 198.0f);
    m_btnBgBrush->SetOpacity(0.08f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(graphBox, 12.0f, 12.0f), m_btnBgBrush.Get());

    const size_t n = s.chikoo.wpmHistory.size();
    float maxScale = std::max(60.0f, s.chikoo.peakWpm);
    const float gPadX = 10.0f, gPadY = 10.0f;
    const float barGap = 4.0f;
    const float innerW = (graphBox.right - graphBox.left) - gPadX * 2.0f;
    const float innerH = (graphBox.bottom - graphBox.top) - gPadY * 2.0f;
    const float barW = std::max(2.0f, (innerW - barGap * (n - 1)) / static_cast<float>(n));

    m_logoBrush->SetColor(speedColor);
    for (size_t i = 0; i < n; ++i) {
        float norm = clampSafe(s.chikoo.wpmHistory[i] / maxScale, 0.0f, 1.0f);
        float bh = std::max(3.0f, innerH * norm);
        float bx = graphBox.left + gPadX + i * (barW + barGap);
        float by = graphBox.bottom - gPadY - bh;
        m_logoBrush->SetOpacity((norm > 0.02f ? 0.82f : 0.16f) * opacity);
        m_d2dContext->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(bx, by, bx + barW, graphBox.bottom - gPadY), 2.0f, 2.0f),
            m_logoBrush.Get());
    }
}

void Renderer::drawExpandedPomodoro(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    const auto& pom = s.pomodoro;
    D2D1_COLOR_F phaseCol = pomodoroAccentColor(pom);
    PomodoroLayout l = computePomodoroLayout(m_logicalWidth, s.width, pom.isCustomMode);

    wchar_t hdrBuf[64] = {};
    if (pom.isCustomMode) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Custom Timer  \x2022  %d min", pom.customMinutes);
    } else {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Focus Timer  \x2022  %d completed", pom.completedFocusCount);
    }
    m_subtextBrush->SetOpacity(0.84f * opacity);
    D2D1_RECT_F hdrRect = D2D1::RectF(xL + padX, 40.0f, l.modeToggle.left - 8.0f, 58.0f);
    m_d2dContext->DrawTextW(hdrBuf, static_cast<UINT32>(std::wcslen(hdrBuf)),
        m_badgeFormat.Get(), hdrRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    m_logoBrush->SetColor(phaseCol);
    m_logoBrush->SetOpacity(0.20f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(l.modeToggle, 10.0f, 10.0f), m_logoBrush.Get());
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_logoBrush->SetOpacity(0.96f * opacity);
    const wchar_t* modeLbl = pom.isCustomMode ? L"Custom" : L"Pomodoro";
    m_d2dContext->DrawTextW(modeLbl, static_cast<UINT32>(std::wcslen(modeLbl)),
        m_badgeFormat.Get(), l.modeToggle, m_logoBrush.Get());

    wchar_t presetBuf[24] = {};
    if (pom.isCustomMode) {
        std::swprintf(presetBuf, ARRAYSIZE(presetBuf), L"%d min", pom.customMinutes);
    } else {
        std::swprintf(presetBuf, ARRAYSIZE(presetBuf), L"%d/%d min", pom.focusMinutes, pom.shortBreakMinutes);
    }
    m_btnBgBrush->SetOpacity(0.12f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(l.preset, 10.0f, 10.0f), m_btnBgBrush.Get());
    m_subtextBrush->SetOpacity(0.94f * opacity);
    m_d2dContext->DrawTextW(presetBuf, static_cast<UINT32>(std::wcslen(presetBuf)),
        m_badgeFormat.Get(), l.preset, m_subtextBrush.Get());
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    const float ringCx = xL + padX + 54.0f;
    const float ringCy = 132.0f;
    const float ringR = 46.0f;
    const float strokeW = 5.0f;

    m_btnBgBrush->SetOpacity(0.14f * opacity);
    m_d2dContext->DrawEllipse(D2D1::Ellipse({ ringCx, ringCy }, ringR, ringR), m_btnBgBrush.Get(), strokeW);

    float frac = clampSafe(pom.progress, 0.0f, 1.0f);
    if (frac >= 0.995f) {
        m_logoBrush->SetColor(phaseCol);
        m_logoBrush->SetOpacity(0.95f * opacity);
        m_d2dContext->DrawEllipse(D2D1::Ellipse({ ringCx, ringCy }, ringR, ringR), m_logoBrush.Get(), strokeW);
    } else if (frac > 0.005f) {
        constexpr float kPi = 3.1415926535f;
        float startAng = -kPi * 0.5f;
        float endAng = startAng + frac * 2.0f * kPi;
        D2D1_POINT_2F pStart = { ringCx, ringCy - ringR };
        D2D1_POINT_2F pEnd   = { ringCx + std::cos(endAng) * ringR, ringCy + std::sin(endAng) * ringR };

        ComPtr<ID2D1PathGeometry> arc;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink))) {
            sink->BeginFigure(pStart, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(
                pEnd, D2D1::SizeF(ringR, ringR), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE,
                (frac > 0.5f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();

            m_logoBrush->SetColor(phaseCol);
            m_logoBrush->SetOpacity(0.95f * opacity);
            m_d2dContext->DrawGeometry(arc.Get(), m_logoBrush.Get(), strokeW, m_roundStroke.Get());
        }
    }

    m_textBrush->SetOpacity(opacity);
    m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_titleFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    D2D1_RECT_F timeR = D2D1::RectF(ringCx - 42.0f, ringCy - 16.0f, ringCx + 42.0f, ringCy + 10.0f);
    m_d2dContext->DrawTextW(pom.timeLabel.c_str(), static_cast<UINT32>(pom.timeLabel.size()),
        m_titleFormat.Get(), timeR, m_textBrush.Get());
    m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    m_titleFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

    if (m_microFormat) {
        const wchar_t* stateTag = pom.isRunning ? L"RUNNING" : (pom.isActive ? L"PAUSED" : L"READY");
        m_logoBrush->SetColor(phaseCol);
        m_logoBrush->SetOpacity(0.92f * opacity);
        D2D1_RECT_F tagR = D2D1::RectF(ringCx - 38.0f, ringCy + 10.0f, ringCx + 38.0f, ringCy + 24.0f);
        m_d2dContext->DrawTextW(stateTag, static_cast<UINT32>(std::wcslen(stateTag)),
            m_microFormat.Get(), tagR, m_logoBrush.Get());
    }

    const float statsLeft = xL + padX + 128.0f;
    m_logoBrush->SetColor(phaseCol);
    m_logoBrush->SetOpacity(opacity);
    D2D1_RECT_F phaseRect = D2D1::RectF(statsLeft, 76.0f, xR - padX, 104.0f);
    m_d2dContext->DrawTextW(pom.phaseLabel.c_str(), static_cast<UINT32>(pom.phaseLabel.size()),
        m_titleFormat.Get(), phaseRect, m_logoBrush.Get());

    if (pom.isCustomMode) {
        auto drawAdjPill = [&](const D2D1_RECT_F& r, const wchar_t* lbl) {
            m_btnBgBrush->SetOpacity(0.11f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 9.0f, 9.0f), m_btnBgBrush.Get());
            m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_textBrush->SetOpacity(0.92f * opacity);
            m_d2dContext->DrawTextW(lbl, static_cast<UINT32>(std::wcslen(lbl)),
                m_badgeFormat.Get(), r, m_textBrush.Get());
            m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        };
        drawAdjPill(l.minus5, L"-5m");
        drawAdjPill(l.minus1, L"-1m");
        drawAdjPill(l.plus1,  L"+1m");
        drawAdjPill(l.plus5,  L"+5m");
    } else {
        const int cycleDone = pom.completedFocusCount % 4;
        for (int i = 0; i < 4; ++i) {
            float dx = statsLeft + 7.0f + static_cast<float>(i) * 18.0f;
            float dy = 118.0f;
            bool filled = (i < cycleDone) ||
                          (pom.completedFocusCount > 0 && cycleDone == 0 && pom.phase == PomodoroPhase::LongBreak);
            if (filled) {
                m_logoBrush->SetColor(phaseCol);
                m_logoBrush->SetOpacity(0.95f * opacity);
                m_d2dContext->FillEllipse(D2D1::Ellipse({ dx, dy }, 4.5f, 4.5f), m_logoBrush.Get());
            } else {
                m_btnBgBrush->SetOpacity(0.24f * opacity);
                m_d2dContext->FillEllipse(D2D1::Ellipse({ dx, dy }, 4.5f, 4.5f), m_btnBgBrush.Get());
            }
        }

        m_subtextBrush->SetOpacity(0.76f * opacity);
        D2D1_RECT_F cycleLbl = D2D1::RectF(statsLeft + 84.0f, 108.0f, xR - padX, 128.0f);
        const wchar_t* cycleHint = L"4 sessions \x2192 Long Break";
        m_d2dContext->DrawTextW(cycleHint, static_cast<UINT32>(std::wcslen(cycleHint)),
            m_badgeFormat.Get(), cycleLbl, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    auto drawActionPill = [&](const D2D1_RECT_F& r, const wchar_t* label, bool primary) {
        if (primary) {
            m_logoBrush->SetColor(phaseCol);
            m_logoBrush->SetOpacity(0.28f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 12.0f, 12.0f), m_logoBrush.Get());
            m_logoBrush->SetOpacity(0.65f * opacity);
            m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(r, 12.0f, 12.0f), m_logoBrush.Get(), 1.1f);
        } else {
            m_btnBgBrush->SetOpacity(0.13f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 12.0f, 12.0f), m_btnBgBrush.Get());
        }

        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        auto* txtBr = primary ? m_textBrush.Get() : m_subtextBrush.Get();
        txtBr->SetOpacity((primary ? 0.98f : 0.92f) * opacity);
        m_d2dContext->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)),
            m_compactFormat.Get(), r, txtBr);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    };

    drawActionPill(l.startPause, pom.isRunning ? L"Pause" : (pom.isActive ? L"Resume" : L"Start"), true);
    drawActionPill(l.reset, L"Reset", false);
    if (!pom.isCustomMode) {
        drawActionPill(l.skip, L"Skip", false);
    }
}

void Renderer::drawExpandedClipboard(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;

    wchar_t hdrBuf[64] = {};
    if (!s.clipboardEnabled) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Clipboard History  \x2022  Off");
    } else {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Clipboard History  \x2022  %zu clips",
                      s.clipboard.items.size());
    }
    m_subtextBrush->SetOpacity(0.84f * opacity);
    D2D1_RECT_F hdrRect = D2D1::RectF(xL + padX, 40.0f, xR - 86.0f, 58.0f);
    m_d2dContext->DrawTextW(hdrBuf, static_cast<UINT32>(std::wcslen(hdrBuf)),
        m_badgeFormat.Get(), hdrRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    if (!s.clipboardEnabled) {
        m_subtextBrush->SetOpacity(0.76f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F r = D2D1::RectF(xL + padX, 90.0f, xR - padX, 150.0f);
        const wchar_t* msg = L"Clipboard History Disabled  \x2022  Enable in Settings";
        m_d2dContext->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)),
            m_compactFormat.Get(), r, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        return;
    }

    if (s.clipboard.items.empty()) {
        m_subtextBrush->SetOpacity(0.76f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F r = D2D1::RectF(xL + padX, 90.0f, xR - padX, 150.0f);
        const wchar_t* msg = L"Copy text anywhere to collect clips here";
        m_d2dContext->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)),
            m_compactFormat.Get(), r, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        return;
    }

    D2D1_RECT_F clearRect = D2D1::RectF(xR - 78.0f, 38.0f, xR - padX, 60.0f);
    m_btnBgBrush->SetOpacity(0.12f * opacity);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(clearRect, 10.0f, 10.0f), m_btnBgBrush.Get());
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_subtextBrush->SetOpacity(0.92f * opacity);
    m_d2dContext->DrawTextW(L"Clear", 5, m_badgeFormat.Get(), clearRect, m_subtextBrush.Get());
    m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    const float startY = 66.0f;
    const float rowH = 34.0f;
    const int count = std::min<int>(static_cast<int>(s.clipboard.items.size()), 4);
    const D2D1_COLOR_F pinAccent = D2D1::ColorF(1.00f, 0.76f, 0.24f, 1.0f);

    for (int i = 0; i < count; ++i) {
        const auto& item = s.clipboard.items[i];
        float top = startY + i * rowH;
        float cy = top + 16.0f;

        D2D1_RECT_F rowBg = D2D1::RectF(xL + padX, top + 1.0f, xR - padX, top + rowH - 3.0f);
        m_btnBgBrush->SetOpacity((item.pinned ? 0.13f : 0.07f) * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rowBg, 10.0f, 10.0f), m_btnBgBrush.Get());

        if (item.pinned) {
            m_logoBrush->SetColor(pinAccent);
            m_logoBrush->SetOpacity(0.32f * opacity);
            m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(rowBg, 10.0f, 10.0f), m_logoBrush.Get(), 0.9f);
        }

        float pinCx = xL + padX + 15.0f;
        if (item.pinned) {
            m_logoBrush->SetColor(pinAccent);
            m_logoBrush->SetOpacity(0.95f * opacity);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ pinCx, cy }, 3.8f, 3.8f), m_logoBrush.Get());
        } else {
            m_subtextBrush->SetOpacity(0.45f * opacity);
            m_d2dContext->DrawEllipse(D2D1::Ellipse({ pinCx, cy }, 3.4f, 3.4f), m_subtextBrush.Get(), 1.15f);
        }

        float delCx = xR - padX - 15.0f;
        m_subtextBrush->SetOpacity(0.60f * opacity);
        m_d2dContext->DrawLine({ delCx - 3.4f, cy - 3.4f }, { delCx + 3.4f, cy + 3.4f },
                               m_subtextBrush.Get(), 1.3f, m_roundStroke.Get());
        m_d2dContext->DrawLine({ delCx + 3.4f, cy - 3.4f }, { delCx - 3.4f, cy + 3.4f },
                               m_subtextBrush.Get(), 1.3f, m_roundStroke.Get());

        m_subtextBrush->SetOpacity(0.68f * opacity);
        D2D1_RECT_F timeRect = D2D1::RectF(xR - padX - 74.0f, top + 2.0f, xR - padX - 28.0f, top + rowH - 2.0f);
        m_d2dContext->DrawTextW(item.timeLabel.c_str(), static_cast<UINT32>(item.timeLabel.size()),
            m_timeRightFormat.Get(), timeRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        m_textBrush->SetOpacity(0.94f * opacity);
        D2D1_RECT_F txtRect = D2D1::RectF(xL + padX + 30.0f, top + 2.0f, xR - padX - 78.0f, top + rowH - 2.0f);
        m_d2dContext->DrawTextW(item.preview.c_str(), static_cast<UINT32>(item.preview.size()),
            m_badgeFormat.Get(), txtRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void Renderer::drawExpandedCalendar(const NotchVisualState& s, float opacity) {
    const float cx = m_logicalWidth * 0.5f;
    const float xL = cx - s.width * 0.5f;
    const float xR = cx + s.width * 0.5f;
    const float padX = 24.0f;
    const auto& cal = s.calendar;

    wchar_t hdrBuf[96] = {};
    if (!s.calendarEnabled) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Calendar  \x2022  Off");
    } else if (cal.googleAuthInProgress) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Calendar  \x2022  Waiting for browser...");
    } else if (cal.googleSyncing) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Calendar  \x2022  Syncing Google...");
    } else if (cal.googleSignedIn) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Calendar  \x2022  Google  \x2022  %zu upcoming",
                      cal.upcomingEvents.size());
    } else if (cal.hasFile) {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Calendar  \x2022  ICS  \x2022  %zu upcoming",
                      cal.upcomingEvents.size());
    } else {
        std::swprintf(hdrBuf, ARRAYSIZE(hdrBuf), L"Calendar  \x2022  Not Connected");
    }

    float hdrRight = cal.googleSignedIn ? (xR - 190.0f) : (xR - 176.0f);
    m_subtextBrush->SetOpacity(0.84f * opacity);
    D2D1_RECT_F hdrRect = D2D1::RectF(xL + padX, 40.0f, hdrRight, 58.0f);
    m_d2dContext->DrawTextW(hdrBuf, static_cast<UINT32>(std::wcslen(hdrBuf)),
        m_badgeFormat.Get(), hdrRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

    if (!s.calendarEnabled) {
        m_subtextBrush->SetOpacity(0.76f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F r = D2D1::RectF(xL + padX, 90.0f, xR - padX, 150.0f);
        const wchar_t* msg = L"Calendar Countdown Disabled  \x2022  Enable in Settings";
        m_d2dContext->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)),
            m_compactFormat.Get(), r, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        return;
    }

    auto drawHeaderPill = [&](const D2D1_RECT_F& r, const wchar_t* lbl, bool accent) {
        if (accent) {
            m_logoBrush->SetColor(D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f));
            m_logoBrush->SetOpacity(0.22f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 10.0f, 10.0f), m_logoBrush.Get());
        } else {
            m_btnBgBrush->SetOpacity(0.12f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 10.0f, 10.0f), m_btnBgBrush.Get());
        }
        m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        auto* txtBr = accent ? m_textBrush.Get() : m_subtextBrush.Get();
        txtBr->SetOpacity((accent ? 0.96f : 0.92f) * opacity);
        m_d2dContext->DrawTextW(lbl, static_cast<UINT32>(std::wcslen(lbl)),
            m_badgeFormat.Get(), r, txtBr, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    };

    // Top-right action pills
    D2D1_RECT_F icsBtn = D2D1::RectF(xR - 64.0f, 38.0f, xR - padX, 60.0f);
    drawHeaderPill(icsBtn, L"ICS", false);

    if (cal.googleSignedIn) {
        D2D1_RECT_F syncBtn = D2D1::RectF(xR - 114.0f, 38.0f, xR - 70.0f, 60.0f);
        drawHeaderPill(syncBtn, cal.googleSyncing ? L"..." : L"Sync", false);

        D2D1_RECT_F signOutBtn = D2D1::RectF(xR - 184.0f, 38.0f, xR - 120.0f, 60.0f);
        drawHeaderPill(signOutBtn, L"Sign Out", false);
    } else if (cal.googleAuthInProgress) {
        D2D1_RECT_F waitBtn = D2D1::RectF(xR - 170.0f, 38.0f, xR - 70.0f, 60.0f);
        drawHeaderPill(waitBtn, L"Signing in...", true);
    } else {
        D2D1_RECT_F signInBtn = D2D1::RectF(xR - 170.0f, 38.0f, xR - 70.0f, 60.0f);
        drawHeaderPill(signInBtn, L"Google Sign In", true);
    }

    if (!cal.googleSignedIn && !cal.hasFile) {
        m_subtextBrush->SetOpacity(0.84f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F msgR = D2D1::RectF(xL + padX, 82.0f, xR - padX, 120.0f);
        const wchar_t* msg = L"Sign in with Google Calendar or drop calendar.ics";
        m_d2dContext->DrawTextW(msg, static_cast<UINT32>(std::wcslen(msg)),
            m_compactFormat.Get(), msgR, m_subtextBrush.Get());

        D2D1_RECT_F googleBtn = D2D1::RectF(cx - 134.0f, 134.0f, cx - 6.0f, 162.0f);
        m_logoBrush->SetColor(D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f));
        m_logoBrush->SetOpacity(0.26f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(googleBtn, 12.0f, 12.0f), m_logoBrush.Get());
        m_textBrush->SetOpacity(0.96f * opacity);
        const wchar_t* gLbl = cal.googleAuthInProgress ? L"Browser Open..." : L"Google Sign In";
        m_d2dContext->DrawTextW(gLbl, static_cast<UINT32>(std::wcslen(gLbl)),
            m_compactFormat.Get(), googleBtn, m_textBrush.Get());

        D2D1_RECT_F openBtn = D2D1::RectF(cx + 6.0f, 134.0f, cx + 134.0f, 162.0f);
        m_btnBgBrush->SetOpacity(0.14f * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(openBtn, 12.0f, 12.0f), m_btnBgBrush.Get());
        m_subtextBrush->SetOpacity(0.94f * opacity);
        m_d2dContext->DrawTextW(L"Open Folder", 11, m_compactFormat.Get(), openBtn, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        if (!cal.statusText.empty()) {
            m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.72f, 0.24f, 1.0f));
            m_logoBrush->SetOpacity(0.90f * opacity);
            D2D1_RECT_F stR = D2D1::RectF(xL + padX, 172.0f, xR - padX, 194.0f);
            m_d2dContext->DrawTextW(cal.statusText.c_str(), static_cast<UINT32>(cal.statusText.size()),
                m_badgeFormat.Get(), stR, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        return;
    }

    if (cal.upcomingEvents.empty()) {
        m_subtextBrush->SetOpacity(0.78f * opacity);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F r = D2D1::RectF(xL + padX, 90.0f, xR - padX, 150.0f);
        const std::wstring msg = !cal.statusText.empty()
            ? cal.statusText
            : L"No upcoming meetings in the next 7 days";
        m_d2dContext->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()),
            m_compactFormat.Get(), r, m_subtextBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        return;
    }

    const float startY = 66.0f;
    const float rowH = 34.0f;
    const int count = std::min<int>(static_cast<int>(cal.upcomingEvents.size()), 4);

    for (int i = 0; i < count; ++i) {
        const auto& ev = cal.upcomingEvents[i];
        float top = startY + i * rowH;
        float cy = top + 16.0f;

        D2D1_COLOR_F evCol = ev.isLive
            ? D2D1::ColorF(0.24f, 0.86f, 0.56f, 1.0f)
            : (ev.minutesUntilStart <= 5
                ? D2D1::ColorF(1.00f, 0.68f, 0.20f, 1.0f)
                : D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f));

        D2D1_RECT_F rowBg = D2D1::RectF(xL + padX, top + 1.0f, xR - padX, top + rowH - 3.0f);
        m_btnBgBrush->SetOpacity((ev.isLive ? 0.13f : 0.07f) * opacity);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rowBg, 10.0f, 10.0f), m_btnBgBrush.Get());

        if (ev.isLive) {
            m_logoBrush->SetColor(evCol);
            m_logoBrush->SetOpacity(0.35f * opacity);
            m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(rowBg, 10.0f, 10.0f), m_logoBrush.Get(), 0.9f);
        }

        m_logoBrush->SetColor(evCol);
        m_logoBrush->SetOpacity(0.95f * opacity);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ xL + padX + 13.0f, cy }, 3.5f, 3.5f), m_logoBrush.Get());

        float rightLimit = xR - padX - 10.0f;

        if (!ev.joinUrl.empty()) {
            D2D1_RECT_F joinRect = D2D1::RectF(xR - padX - 50.0f, top + 5.0f, xR - padX - 6.0f, top + 27.0f);
            m_logoBrush->SetColor(evCol);
            m_logoBrush->SetOpacity(0.24f * opacity);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(joinRect, 8.0f, 8.0f), m_logoBrush.Get());

            m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_textBrush->SetOpacity(0.96f * opacity);
            m_d2dContext->DrawTextW(L"Join", 4, m_badgeFormat.Get(), joinRect, m_textBrush.Get());
            m_badgeFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

            rightLimit = joinRect.left - 8.0f;
        }

        m_logoBrush->SetColor(evCol);
        m_logoBrush->SetOpacity(0.94f * opacity);
        D2D1_RECT_F cdRect = D2D1::RectF(rightLimit - 88.0f, top + 2.0f, rightLimit, top + rowH - 2.0f);
        m_d2dContext->DrawTextW(ev.countdownLabel.c_str(), static_cast<UINT32>(ev.countdownLabel.size()),
            m_timeRightFormat.Get(), cdRect, m_logoBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        std::wstring label = ev.summary + L"  \x2022  " + ev.timeRangeLabel;
        m_textBrush->SetOpacity(0.94f * opacity);
        D2D1_RECT_F titleRect = D2D1::RectF(xL + padX + 24.0f, top + 2.0f, rightLimit - 92.0f, top + rowH - 2.0f);
        m_d2dContext->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()),
            m_badgeFormat.Get(), titleRect, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void Renderer::drawChikooBubble(const NotchVisualState& s) {
    float t = clampSafe(s.chikooBubbleAlpha, 0.0f, 1.0f);
    if (t <= 0.01f) return;

    const float cxNotch = m_logicalWidth * 0.5f;
    const float xR = cxNotch + s.width * 0.5f;
    const float baseR = 20.0f;
    const float startX = xR - baseR * 0.5f;
    const float targetX = xR + s.earRadius + 10.0f + baseR;

    const float bx = startX + (targetX - startX) * t;
    const float by = clampSafe(s.height * 0.5f, baseR + 2.0f, 26.0f);

    const float scale = (0.55f + 0.45f * t) * (1.0f - 0.06f * s.keycapPress);
    const float r = baseR * scale;

    D2D1_COLOR_F speedColor = chikooSpeedColor(s.chikoo.wpm);

    m_fillBrush->SetOpacity(t);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ bx, by }, r, r), m_fillBrush.Get());
    m_fillBrush->SetOpacity(1.0f);

    m_borderBrush->SetOpacity((0.18f + 0.14f * s.keycapPress) * t);
    m_d2dContext->DrawEllipse(D2D1::Ellipse({ bx, by }, r - 0.6f, r - 0.6f), m_borderBrush.Get(), 1.1f);

    float speedFrac = clampSafe(s.chikoo.wpm / 100.0f, 0.0f, 1.0f);
    if (speedFrac > 0.02f) {
        const float ringR = r - 1.4f;
        m_logoBrush->SetColor(speedColor);
        m_logoBrush->SetOpacity((0.60f + 0.35f * s.keycapPress) * t);

        if (speedFrac >= 0.99f) {
            m_d2dContext->DrawEllipse(D2D1::Ellipse({ bx, by }, ringR, ringR), m_logoBrush.Get(), 1.6f);
        } else {
            const float startAngle = -1.5707963f;
            const float sweepAngle = speedFrac * 6.2831853f;
            const float endAngle = startAngle + sweepAngle;

            D2D1_POINT_2F pStart = { bx + std::cos(startAngle) * ringR, by + std::sin(startAngle) * ringR };
            D2D1_POINT_2F pEnd   = { bx + std::cos(endAngle) * ringR,   by + std::sin(endAngle) * ringR };

            ComPtr<ID2D1PathGeometry> arc;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink))) {
                sink->BeginFigure(pStart, D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(
                    pEnd, D2D1::SizeF(ringR, ringR), 0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    (speedFrac > 0.5f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                sink->Close();
                m_d2dContext->DrawGeometry(arc.Get(), m_logoBrush.Get(), 1.6f, m_roundStroke.Get());
            }
        }
    }

    if (t > 0.35f) {
        float textAlpha = clampSafe((t - 0.35f) / 0.65f, 0.0f, 1.0f);
        wchar_t wBuf[16] = {};
        std::swprintf(wBuf, ARRAYSIZE(wBuf), L"%d", static_cast<int>(std::round(s.chikoo.wpm)));

        m_logoBrush->SetColor(speedColor);
        m_logoBrush->SetOpacity(0.96f * textAlpha);
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        D2D1_RECT_F wpmRect = D2D1::RectF(bx - r, by - 12.5f * scale, bx + r, by + 3.5f * scale);
        m_d2dContext->DrawTextW(wBuf, static_cast<UINT32>(std::wcslen(wBuf)),
            m_compactFormat.Get(), wpmRect, m_logoBrush.Get());
        m_compactFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        if (m_microFormat) {
            std::wstring legend = s.chikoo.lastKey.empty() ? L"WPM" : s.chikoo.lastKey;
            m_subtextBrush->SetOpacity(0.85f * textAlpha);
            D2D1_RECT_F keyRect = D2D1::RectF(bx - r + 2.0f, by + 2.5f * scale, bx + r - 2.0f, by + 15.0f * scale);
            m_d2dContext->DrawTextW(legend.c_str(), static_cast<UINT32>(legend.size()),
                m_microFormat.Get(), keyRect, m_subtextBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }
}

void Renderer::render(const NotchVisualState& state) {
    m_marqueeActive = false;

    m_d2dContext->BeginDraw();
    m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    if (state.offsetY > -(state.height + 2.0f)) {
        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(0.0f, state.offsetY));

        if (auto path = buildNotchGeometry(state)) {
            drawChikooBubble(state);

            m_d2dContext->FillGeometry(path.Get(), m_fillBrush.Get());

            if (state.height < 11.0f) {
                float slitAlpha = clampSafe((11.0f - state.height) / 5.0f, 0.0f, 1.0f);
                const float cx = m_logicalWidth * 0.5f;
                const float barW = std::min(state.width * 0.42f, 48.0f);
                float topY = 1.8f;
                float botY = std::max(3.6f, state.height - 1.8f);
                float pulse = 0.65f + 0.35f * std::sin(state.animTime * 4.5f);

                if (state.camActive && state.micActive) {
                    D2D1_ROUNDED_RECT camBar = D2D1::RoundedRect(
                        D2D1::RectF(cx - barW * 0.5f, topY, cx - 2.0f, botY), 1.2f, 1.2f);
                    D2D1_ROUNDED_RECT micBar = D2D1::RoundedRect(
                        D2D1::RectF(cx + 2.0f, topY, cx + barW * 0.5f, botY), 1.2f, 1.2f);

                    m_logoBrush->SetColor(D2D1::ColorF(0.19f, 0.85f, 0.42f, 1.0f));
                    m_logoBrush->SetOpacity(0.95f * pulse * slitAlpha);
                    m_d2dContext->FillRoundedRectangle(camBar, m_logoBrush.Get());

                    m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.58f, 0.08f, 1.0f));
                    m_logoBrush->SetOpacity(0.95f * pulse * slitAlpha);
                    m_d2dContext->FillRoundedRectangle(micBar, m_logoBrush.Get());
                } else {
                    D2D1_ROUNDED_RECT grip = D2D1::RoundedRect(
                        D2D1::RectF(cx - barW * 0.5f, topY, cx + barW * 0.5f, botY), 1.2f, 1.2f);
                    if (state.camActive) {
                        m_logoBrush->SetColor(D2D1::ColorF(0.19f, 0.85f, 0.42f, 1.0f));
                        m_logoBrush->SetOpacity(0.95f * pulse * slitAlpha);
                        m_d2dContext->FillRoundedRectangle(grip, m_logoBrush.Get());
                    } else if (state.micActive) {
                        m_logoBrush->SetColor(D2D1::ColorF(1.00f, 0.58f, 0.08f, 1.0f));
                        m_logoBrush->SetOpacity(0.95f * pulse * slitAlpha);
                        m_d2dContext->FillRoundedRectangle(grip, m_logoBrush.Get());
                    } else if (state.hasMedia && state.isPlaying) {
                        m_accentBrush->SetColor(m_accentColor);
                        m_accentBrush->SetOpacity(0.85f * slitAlpha);
                        m_d2dContext->FillRoundedRectangle(grip, m_accentBrush.Get());
                    } else {
                        m_borderBrush->SetOpacity(0.45f * slitAlpha);
                        m_d2dContext->FillRoundedRectangle(grip, m_borderBrush.Get());
                    }
                }
            }

            bool calIdle = state.calendarEnabled && state.calendar.hasUpcoming &&
                           (state.calendar.nextEvent.isLive || state.calendar.nextEvent.minutesUntilStart <= 60);

            bool hasAnyContent = state.hasMedia || state.height > 80.0f ||
                                 state.volumeHudAlpha > 0.01f || state.batteryHudAlpha > 0.01f ||
                                 state.deviceHudAlpha > 0.01f || state.audioDeviceConnected ||
                                 state.micActive || state.camActive || state.weather.valid ||
                                 state.btAvailable || state.pomodoro.isActive || calIdle;

            if (hasAnyContent && state.height > 20.0f) {
                m_d2dContext->PushLayer(
                    D2D1::LayerParameters(D2D1::InfiniteRect(), path.Get()), nullptr);

                float expandAlpha = clampSafe((state.height - 80.0f) / 70.0f, 0.0f, 1.0f);
                float compactBase = clampSafe((state.height - 20.0f) / 10.0f, 0.0f, 1.0f) *
                                    (1.0f - clampSafe((state.height - 56.0f) / 34.0f, 0.0f, 1.0f));
                float hudOverlay = clampSafe(
                    std::max({ state.volumeHudAlpha, state.batteryHudAlpha, state.deviceHudAlpha }), 0.0f, 1.0f);

                float baseGate = clampSafe(1.0f - hudOverlay * 2.5f, 0.0f, 1.0f);
                float volGate  = clampSafe((state.volumeHudAlpha - 0.45f) / 0.55f, 0.0f, 1.0f);
                float battGate = clampSafe((state.batteryHudAlpha - 0.45f) / 0.55f, 0.0f, 1.0f);
                float devGate  = clampSafe((state.deviceHudAlpha - 0.45f) / 0.55f, 0.0f, 1.0f);

                if (state.hasMedia) {
                    float compactMediaAlpha = compactBase * baseGate;
                    if (compactMediaAlpha > 0.01f) {
                        drawCompactMedia(state, compactMediaAlpha);
                    }
                }

                float compactStatusAlpha = compactBase * baseGate;
                if (compactStatusAlpha > 0.01f &&
                    (state.audioDeviceConnected || state.micActive || state.camActive ||
                     state.weather.valid || state.btAvailable || state.pomodoro.isActive || calIdle)) {
                    drawIdleStatusIndicators(state, compactStatusAlpha);
                }

                if (volGate > 0.01f) {
                    float compactHudAlpha = compactBase * volGate;
                    if (compactHudAlpha > 0.01f) {
                        drawVolumeHud(state, compactHudAlpha);
                    }
                }

                if (battGate > 0.01f && state.volumeHudAlpha < 0.1f && state.deviceHudAlpha < 0.1f) {
                    float compactBattAlpha = compactBase * battGate;
                    if (compactBattAlpha > 0.01f) {
                        drawBatteryHud(state, compactBattAlpha);
                    }
                }

                if (devGate > 0.01f && state.volumeHudAlpha < 0.1f) {
                    float compactDevAlpha = compactBase * devGate;
                    if (compactDevAlpha > 0.01f) {
                        drawDeviceHud(state, compactDevAlpha);
                    }
                }

                if (expandAlpha > 0.01f) {
                    drawTabBar(state, expandAlpha);
                    drawSettingsGear(state, expandAlpha);

                    D2D1_MATRIX_3X2_F baseTransform;
                    m_d2dContext->GetTransform(&baseTransform);

                    float t0 = (0.0f - state.tabSlide) * state.width;
                    if (std::fabs(t0) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t0, 0.0f) * baseTransform);
                        if (state.hasMedia) {
                            drawExpandedMedia(state, expandAlpha);
                        } else {
                            drawExpandedEmptyMedia(state, expandAlpha);
                        }
                        float pillAlpha = expandAlpha * clampSafe(1.0f - state.volumeHudAlpha * 2.5f, 0.0f, 1.0f);
                        if (pillAlpha > 0.01f) {
                            drawExpandedStatusPills(state, pillAlpha);
                        }
                        if (volGate > 0.01f) {
                            drawExpandedVolumeInline(state, expandAlpha * volGate);
                        }
                    }

                    float t1 = (1.0f - state.tabSlide) * state.width;
                    if (std::fabs(t1) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t1, 0.0f) * baseTransform);
                        drawExpandedWeather(state, expandAlpha);
                    }

                    float t2 = (2.0f - state.tabSlide) * state.width;
                    if (std::fabs(t2) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t2, 0.0f) * baseTransform);
                        drawExpandedMixer(state, expandAlpha);
                    }

                    float t3 = (3.0f - state.tabSlide) * state.width;
                    if (std::fabs(t3) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t3, 0.0f) * baseTransform);
                        drawExpandedChikoo(state, expandAlpha);
                    }

                    float t4 = (4.0f - state.tabSlide) * state.width;
                    if (std::fabs(t4) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t4, 0.0f) * baseTransform);
                        drawExpandedPomodoro(state, expandAlpha);
                    }

                    float t5 = (5.0f - state.tabSlide) * state.width;
                    if (std::fabs(t5) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t5, 0.0f) * baseTransform);
                        drawExpandedClipboard(state, expandAlpha);
                    }

                    float t6 = (6.0f - state.tabSlide) * state.width;
                    if (std::fabs(t6) < state.width + 20.0f) {
                        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Translation(t6, 0.0f) * baseTransform);
                        drawExpandedCalendar(state, expandAlpha);
                    }

                    m_d2dContext->SetTransform(baseTransform);
                }

                m_d2dContext->PopLayer();
            }

            if (state.deviceHudAlpha > 0.15f) {
                D2D1_COLOR_F devBorder = D2D1::ColorF(0.24f, 0.86f, 0.52f, 1.0f);
                if (state.btToastActive) {
                    if (!state.btToastPositive) {
                        devBorder = D2D1::ColorF(0.62f, 0.66f, 0.74f, 1.0f);
                    } else if (state.btToastStatus == L"On") {
                        devBorder = D2D1::ColorF(0.26f, 0.66f, 1.00f, 1.0f);
                    }
                }
                m_logoBrush->SetColor(devBorder);
                m_logoBrush->SetOpacity(0.32f * state.deviceHudAlpha);
                m_d2dContext->DrawGeometry(path.Get(), m_logoBrush.Get(), 1.2f);
            } else if (state.batteryHudAlpha > 0.15f) {
                D2D1_COLOR_F battBorder = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
                if (state.batteryPluggedIn || state.batteryCharging) {
                    battBorder = D2D1::ColorF(0.20f, 0.85f, 0.45f, 1.0f);
                } else if (state.batteryCritical) {
                    battBorder = D2D1::ColorF(0.96f, 0.28f, 0.30f, 1.0f);
                } else if (state.batteryLow) {
                    battBorder = D2D1::ColorF(0.98f, 0.68f, 0.16f, 1.0f);
                }
                m_logoBrush->SetColor(battBorder);
                m_logoBrush->SetOpacity(0.32f * state.batteryHudAlpha);
                m_d2dContext->DrawGeometry(path.Get(), m_logoBrush.Get(), 1.2f);
            } else if (state.hasMedia) {
                m_accentBrush->SetColor(m_accentColor);
                m_accentBrush->SetOpacity(state.borderOpacity * 1.15f);
                m_d2dContext->DrawGeometry(path.Get(), m_accentBrush.Get(), 1.0f);
            } else {
                m_borderBrush->SetOpacity(state.borderOpacity);
                m_d2dContext->DrawGeometry(path.Get(), m_borderBrush.Get(), 1.0f);
            }
        }

        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
    }

    m_d2dContext->EndDraw();
    m_swapChain->Present(1, 0);
}