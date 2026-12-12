#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "ambient_lock.hpp"
#include "settings.hpp"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr wchar_t kAmbientLockClassName[] = L"VizNotchAmbientLockClass";

    float expSmooth(float cur, float tgt, float rate, float dt) {
        float k = 1.0f - std::exp(-rate * std::clamp(dt, 0.0005f, 0.05f));
        return cur + (tgt - cur) * k;
    }

    bool ptInRect(float x, float y, const D2D1_RECT_F& r) {
        return (r.right > r.left) && (r.bottom > r.top) &&
               x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    void setEllipsis(IDWriteFactory* fac, IDWriteTextFormat* fmt) {
        if (!fac || !fmt) return;
        ComPtr<IDWriteInlineObject> ell;
        if (SUCCEEDED(fac->CreateEllipsisTrimmingSign(fmt, &ell))) {
            DWRITE_TRIMMING trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            fmt->SetTrimming(&trim, ell.Get());
        }
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
}

const wchar_t* AmbientLockOverlay::backdropName(int index) {
    switch (index) {
    case 1: return L"Ambient Aura";
    case 2: return L"Album Wash";
    case 3: return L"Live Lyrics";
    default: return L"OLED Black";
    }
}

const wchar_t* AmbientLockOverlay::layoutName(int index) {
    switch (index) {
    case 1: return L"Editorial Split";
    case 2: return L"Minimal Corner";
    default: return L"Classic Center";
    }
}

bool AmbientLockOverlay::initialize(HINSTANCE hInstance, HWND ownerHwnd,
                                    const RECT& monitorRect, float dpi) {
    if (!hInstance) hInstance = GetModuleHandleW(nullptr);
    if (dpi < 48.0f) dpi = 96.0f;
    m_ownerHwnd = ownerHwnd;

    WNDCLASSEXW existing = {};
    if (!GetClassInfoExW(hInstance, kAmbientLockClassName, &existing)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = sWndProc;
        wc.hInstance = hInstance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = kAmbientLockClassName;
        RegisterClassExW(&wc);
    }

    int w = std::max(1, static_cast<int>(monitorRect.right - monitorRect.left));
    int h = std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top));

    DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP;
    m_hwnd = CreateWindowExW(
        exStyle, kAmbientLockClassName, L"Viz-Notch Lockscreen", WS_POPUP,
        monitorRect.left, monitorRect.top, w, h,
        nullptr, nullptr, hInstance, this);
    if (!m_hwnd) return false;

    if (!createDeviceResources()) return false;
    if (!createSwapChain(static_cast<UINT>(w), static_cast<UINT>(h), dpi)) return false;

    m_physW = static_cast<UINT>(w);
    m_physH = static_cast<UINT>(h);
    m_dpi = dpi;
    m_logW = static_cast<float>(w) * 96.0f / dpi;
    m_logH = static_cast<float>(h) * 96.0f / dpi;

    initDustStars();
    return true;
}

void AmbientLockOverlay::initDustStars() {
    m_stars.clear();
    m_stars.reserve(42);
    uint32_t seed = 0x71E9A43u;
    auto nextF = [&]() -> float {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>((seed >> 8) & 0xFFFFu) / 65535.0f;
    };
    for (int i = 0; i < 42; ++i) {
        DustStar ds;
        ds.x = nextF();
        ds.y = nextF();
        ds.r = 0.8f + nextF() * 1.4f;
        ds.speed = 0.005f + nextF() * 0.009f;
        ds.phase = nextF() * 6.283185f;
        ds.alpha = 0.20f + nextF() * 0.45f;
        m_stars.push_back(ds);
    }
}

bool AmbientLockOverlay::createDeviceResources() {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                 levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                 &m_d3dDevice, nullptr, &m_d3dContext))) {
        return false;
    }
    if (FAILED(m_d3dDevice.As(&m_dxgiDevice))) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf()))) return false;
    if (FAILED(m_d2dFactory->CreateDevice(m_dxgiDevice.Get(), &m_d2dDevice))) return false;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext))) return false;

    m_d2dContext->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &m_brush);

    D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND);
    m_d2dFactory->CreateStrokeStyle(sp, nullptr, 0, &m_roundStroke);

    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf())))) {
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            18.0f, L"en-US", &m_titleFmt);
        setEllipsis(m_dwrite.Get(), m_titleFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            13.0f, L"en-US", &m_artistFmt);
        setEllipsis(m_dwrite.Get(), m_artistFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            12.0f, L"en-US", &m_pillFmt);
        if (m_pillFmt) {
            m_pillFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_pillFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_pillFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.0f, L"en-US", &m_smallFmt);
        if (m_smallFmt) {
            m_smallFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_smallFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_smallFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }

        m_clock.initialize(m_d2dFactory.Get(), m_d2dContext.Get(), m_dwrite.Get());
        m_liveLyrics.initialize(m_d2dFactory.Get(), m_d2dContext.Get(), m_dwrite.Get());
    }

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&m_wicFactory));
    return true;
}

bool AmbientLockOverlay::createSwapChain(UINT physW, UINT physH, float dpi) {
    if (dpi < 48.0f) dpi = 96.0f;

    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(m_dxgiDevice->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = physW;
    desc.Height = physH;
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
    if (FAILED(m_dcompDevice->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget))) return false;
    if (FAILED(m_dcompDevice->CreateVisual(&m_dcompVisual))) return false;

    m_dcompVisual->SetContent(m_swapChain.Get());
    m_dcompTarget->SetRoot(m_dcompVisual.Get());
    m_dcompDevice->Commit();
    return true;
}

bool AmbientLockOverlay::resizeSwapChain(UINT physW, UINT physH, float dpi) {
    if (!m_swapChain || !m_d2dContext || physW == 0 || physH == 0) return false;
    if (dpi < 48.0f) dpi = 96.0f;

    m_d2dContext->SetTarget(nullptr);
    m_d2dTarget.Reset();
    if (FAILED(m_swapChain->ResizeBuffers(2, physW, physH, DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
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

    if (m_dcompDevice) {
        m_dcompDevice->Commit();
    }

    m_physW = physW;
    m_physH = physH;
    m_dpi = dpi;
    m_logW = static_cast<float>(physW) * 96.0f / dpi;
    m_logH = static_cast<float>(physH) * 96.0f / dpi;
    return true;
}

void AmbientLockOverlay::setMonitorRect(const RECT& monitorRect, float dpi) {
    if (!m_hwnd) return;
    if (dpi < 48.0f) dpi = 96.0f;

    UINT w = static_cast<UINT>(std::max(1, static_cast<int>(monitorRect.right - monitorRect.left)));
    UINT h = static_cast<UINT>(std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top)));

    SetWindowPos(m_hwnd, HWND_TOPMOST,
                 monitorRect.left, monitorRect.top,
                 static_cast<int>(w), static_cast<int>(h),
                 SWP_NOACTIVATE);

    if (w != m_physW || h != m_physH || std::fabs(dpi - m_dpi) > 0.5f) {
        resizeSwapChain(w, h, dpi);
    }
}

void AmbientLockOverlay::updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version) {
    if (version == m_loadedArtVersion) return;
    m_loadedArtVersion = version;
    m_albumArt.Reset();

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

    m_d2dContext->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &m_albumArt);
}

void AmbientLockOverlay::activate() {
    if (!m_hwnd) return;
    m_active = true;
    m_hoveredBtn = LockButton::None;
    ShowWindow(m_hwnd, SW_SHOW);
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(m_hwnd);
    SetFocus(m_hwnd);
    m_visible = true;
}

void AmbientLockOverlay::dismiss() {
    m_active = false;
    m_hoveredBtn = LockButton::None;
}

LRESULT CALLBACK AmbientLockOverlay::sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AmbientLockOverlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<AmbientLockOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<AmbientLockOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

AmbientLockOverlay::LockButton AmbientLockOverlay::hitTestButton(float lx, float ly) const {
    if (ptInRect(lx, ly, m_btnPrev))   return LockButton::Prev;
    if (ptInRect(lx, ly, m_btnPlay))   return LockButton::PlayPause;
    if (ptInRect(lx, ly, m_btnNext))   return LockButton::Next;
    if (ptInRect(lx, ly, m_btnUnlock)) return LockButton::Unlock;
    return LockButton::None;
}

LRESULT AmbientLockOverlay::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_KEYDOWN:
        if (!m_interactive || wParam == VK_ESCAPE || wParam == VK_SPACE || wParam == VK_RETURN) {
            dismiss();
        }
        return 0;

    case WM_MOUSEMOVE: {
        float lx = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / m_dpi;
        float ly = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / m_dpi;
        m_hoveredBtn = hitTestButton(lx, ly);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        if (!m_interactive) {
            dismiss();
            return 0;
        }
        float lx = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / m_dpi;
        float ly = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / m_dpi;
        LockButton btn = hitTestButton(lx, ly);

        if (btn == LockButton::Prev && m_ownerHwnd) {
            PostMessageW(m_ownerHwnd, WM_LOCK_MEDIA_CMD, 0, 0);
        } else if (btn == LockButton::PlayPause && m_ownerHwnd) {
            PostMessageW(m_ownerHwnd, WM_LOCK_MEDIA_CMD, 1, 0);
        } else if (btn == LockButton::Next && m_ownerHwnd) {
            PostMessageW(m_ownerHwnd, WM_LOCK_MEDIA_CMD, 2, 0);
        } else if (btn == LockButton::Unlock) {
            dismiss();
        }
        return 0;
    }

    case WM_RBUTTONDOWN:
        dismiss();
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

void AmbientLockOverlay::resolvePalette(const AmbientLockRenderParams& p,
                                        D2D1_COLOR_F& outPrimary,
                                        D2D1_COLOR_F& outSecondary) const {
    switch (p.colorTheme) {
    case 1:
        outPrimary   = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f);
        outSecondary = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f);
        return;
    case 2:
        outPrimary   = D2D1::ColorF(0.05f, 0.92f, 1.00f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.16f, 0.72f, 1.0f);
        return;
    case 3:
        outPrimary   = D2D1::ColorF(1.00f, 0.34f, 0.24f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.72f, 0.18f, 1.0f);
        return;
    case 4:
        outPrimary   = D2D1::ColorF(0.14f, 0.92f, 0.56f, 1.0f);
        outSecondary = D2D1::ColorF(0.10f, 0.68f, 0.96f, 1.0f);
        return;
    case 5:
        outPrimary   = D2D1::ColorF(0.84f, 0.88f, 0.96f, 1.0f);
        outSecondary = D2D1::ColorF(0.55f, 0.60f, 0.72f, 1.0f);
        return;
    default:
        if (p.hasMedia) {
            outPrimary = p.albumAccent;
            outSecondary = D2D1::ColorF(
                std::clamp(1.0f - p.albumAccent.r * 0.55f + 0.14f, 0.15f, 1.0f),
                std::clamp(1.0f - p.albumAccent.g * 0.45f + 0.12f, 0.15f, 1.0f),
                std::clamp(1.0f - p.albumAccent.b * 0.35f + 0.20f, 0.22f, 1.0f),
                1.0f);
        } else {
            outPrimary   = D2D1::ColorF(0.36f, 0.28f, 0.96f, 1.0f);
            outSecondary = D2D1::ColorF(0.12f, 0.76f, 0.98f, 1.0f);
        }
        return;
    }
}

void AmbientLockOverlay::drawBackdrop(const AmbientLockRenderParams& p,
                                      D2D1_COLOR_F c1, D2D1_COLOR_F c2, float alpha) {
    // Base solid dark canvas
    m_brush->SetColor(D2D1::ColorF(0.012f, 0.014f, 0.020f, 1.0f));
    m_brush->SetOpacity(alpha);
    m_d2dContext->FillRectangle(D2D1::RectF(0.0f, 0.0f, m_logW, m_logH), m_brush.Get());

    if (p.backdropMode == LockBackdropMode::OledBlack) {
        m_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
        m_brush->SetOpacity(alpha);
        m_d2dContext->FillRectangle(D2D1::RectF(0.0f, 0.0f, m_logW, m_logH), m_brush.Get());
        return;
    }

    if (p.backdropMode == LockBackdropMode::AlbumWash && m_albumArt && p.hasMedia) {
        auto bsz = m_albumArt->GetSize();
        float coverScale = std::max(m_logW / std::max(1.0f, bsz.width),
                                    m_logH / std::max(1.0f, bsz.height));
        float drawW = bsz.width * coverScale;
        float drawH = bsz.height * coverScale;
        float ox = (m_logW - drawW) * 0.5f;
        float oy = (m_logH - drawH) * 0.5f;

        m_d2dContext->DrawBitmap(
            m_albumArt.Get(),
            D2D1::RectF(ox, oy, ox + drawW, oy + drawH),
            0.34f * alpha,
            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);

        // Dark radial vignette for high-contrast typography
        D2D1_GRADIENT_STOP stops[2] = {
            { 0.0f, D2D1::ColorF(0.02f, 0.02f, 0.03f, 0.42f * alpha) },
            { 1.0f, D2D1::ColorF(0.01f, 0.01f, 0.02f, 0.86f * alpha) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 2, &sc)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ m_logW * 0.5f, m_logH * 0.48f }, { 0.0f, 0.0f },
                                                    m_logW * 0.65f, m_logH * 0.65f),
                sc.Get(), &br))) {
            m_d2dContext->FillRectangle(D2D1::RectF(0.0f, 0.0f, m_logW, m_logH), br.Get());
        }
        return;
    }

    // Ambient Aura (also fallback for Album Wash when no album art is loaded)
    auto drawOrb = [&](float ox, float oy, float r, D2D1_COLOR_F col, float a) {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, D2D1::ColorF(col.r, col.g, col.b, a) },
            { 0.48f, D2D1::ColorF(col.r, col.g, col.b, a * 0.30f) },
            { 1.00f, D2D1::ColorF(col.r, col.g, col.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 3, &sc)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ ox, oy }, { 0.0f, 0.0f }, r, r * 0.85f),
                sc.Get(), &br))) {
            m_d2dContext->FillEllipse(D2D1::Ellipse({ ox, oy }, r, r * 0.85f), br.Get());
        }
    };

    const float t = p.animTime;
    const float baseR = std::min(m_logW, m_logH) * 0.42f;
    drawOrb(m_logW * 0.38f + std::sin(t * 0.22f) * 90.0f,
            m_logH * 0.44f + std::cos(t * 0.19f) * 60.0f,
            baseR, c1, 0.26f * alpha);
    drawOrb(m_logW * 0.64f + std::cos(t * 0.20f + 1.4f) * 90.0f,
            m_logH * 0.54f + std::sin(t * 0.17f + 0.7f) * 60.0f,
            baseR * 0.92f, c2, 0.22f * alpha);

    // Subtle drifting dust stars
    for (const auto& ds : m_stars) {
        float px = std::fmod(ds.x + std::sin(t * 0.3f + ds.phase) * 0.012f + 1.0f, 1.0f) * m_logW;
        float py = std::fmod(ds.y - t * ds.speed, 1.0f);
        if (py < 0.0f) py += 1.0f;
        py *= m_logH;
        float tw = 0.55f + 0.45f * std::sin(t * 1.4f + ds.phase * 2.0f);
        m_brush->SetColor(D2D1::ColorF(0.92f, 0.95f, 1.0f, 1.0f));
        m_brush->SetOpacity(ds.alpha * tw * alpha);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ px, py }, ds.r, ds.r), m_brush.Get());
    }

    // Live Lyrics layer behind lockscreen widgets when selected
    if (p.backdropMode == LockBackdropMode::LiveLyrics && p.hasMedia) {
        LiveLyricsRenderParams llp;
        llp.style       = p.lyricsStyle;
        llp.colorTheme  = p.lyricsColorTheme;
        llp.logW        = m_logW;
        llp.logH        = m_logH;
        llp.scale       = p.lyricsScale;
        llp.alpha       = alpha * 0.92f;
        llp.backdrop    = false;
        llp.primary     = c1;
        llp.secondary   = c2;
        llp.hasMedia    = p.hasMedia;
        llp.isPlaying   = p.isPlaying;
        llp.trackTitle  = p.title;
        llp.trackArtist = p.artist;
        llp.positionMs  = p.positionMs;
        llp.offsetMs    = p.lyricsOffsetMs;
        llp.animTime    = p.animTime;
        llp.dt          = p.dt;
        m_liveLyrics.render(llp, p.lyrics);
    }
}

void AmbientLockOverlay::drawMediaCard(const AmbientLockRenderParams& p,
                                       const D2D1_RECT_F& card, D2D1_COLOR_F accent, float alpha) {
    // Glass surface
    m_brush->SetColor(D2D1::ColorF(0.06f, 0.065f, 0.09f, 1.0f));
    m_brush->SetOpacity(0.76f * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(card, 18.0f, 18.0f), m_brush.Get());

    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_brush->SetOpacity(0.12f * alpha);
    m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(card, 18.0f, 18.0f), m_brush.Get(), 1.0f);

    float artSz = 68.0f;
    float artTop = card.top + (card.bottom - card.top - artSz) * 0.5f;
    D2D1_RECT_F artR = D2D1::RectF(card.left + 14.0f, artTop, card.left + 14.0f + artSz, artTop + artSz);

    if (m_albumArt) {
        ComPtr<ID2D1BitmapBrush> bmpBr;
        if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(m_albumArt.Get(), &bmpBr))) {
            auto bsz = m_albumArt->GetSize();
            bmpBr->SetTransform(
                D2D1::Matrix3x2F::Scale(artSz / bsz.width, artSz / bsz.height) *
                D2D1::Matrix3x2F::Translation(artR.left, artR.top));
            bmpBr->SetOpacity(alpha);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(artR, 11.0f, 11.0f), bmpBr.Get());
        }
    } else {
        m_brush->SetColor(accent);
        m_brush->SetOpacity(0.35f * alpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(artR, 11.0f, 11.0f), m_brush.Get());
    }

    float textLeft = artR.right + 14.0f;
    float textRight = p.interactiveMode ? (card.right - 122.0f) : (card.right - 16.0f);

    std::wstring title = !p.title.empty() ? p.title : L"Now Playing";
    std::wstring artist = !p.artist.empty() ? p.artist : L"";

    if (m_titleFmt) {
        m_brush->SetColor(D2D1::ColorF(0.97f, 0.98f, 1.0f, 1.0f));
        m_brush->SetOpacity(alpha);
        m_d2dContext->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()),
            m_titleFmt.Get(), D2D1::RectF(textLeft, card.top + 16.0f, textRight, card.top + 40.0f),
            m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    if (m_artistFmt && !artist.empty()) {
        m_brush->SetColor(D2D1::ColorF(0.70f, 0.74f, 0.82f, 1.0f));
        m_brush->SetOpacity(0.88f * alpha);
        m_d2dContext->DrawTextW(artist.c_str(), static_cast<UINT32>(artist.size()),
            m_artistFmt.Get(), D2D1::RectF(textLeft, card.top + 40.0f, textRight, card.top + 60.0f),
            m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Progress bar
    if (p.durationMs > 0) {
        float prog = std::clamp(static_cast<float>(p.positionMs) / static_cast<float>(p.durationMs), 0.0f, 1.0f);
        float barY = card.bottom - 18.0f;
        D2D1_RECT_F rail = D2D1::RectF(textLeft, barY, textRight, barY + 3.5f);
        m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_brush->SetOpacity(0.16f * alpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, 2.0f, 2.0f), m_brush.Get());

        float fillR = textLeft + (textRight - textLeft) * prog;
        if (fillR > textLeft + 2.0f) {
            m_brush->SetColor(accent);
            m_brush->SetOpacity(0.95f * alpha);
            m_d2dContext->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(textLeft, barY, fillR, barY + 3.5f), 2.0f, 2.0f),
                m_brush.Get());
        }
    }

    // Interactive Prev / Play-Pause / Next buttons
    if (p.interactiveMode) {
        float cy = (card.top + card.bottom) * 0.5f;
        float bx = card.right - 108.0f;
        m_btnPrev = D2D1::RectF(bx,        cy - 16.0f, bx + 30.0f, cy + 16.0f);
        m_btnPlay = D2D1::RectF(bx + 34.0f, cy - 18.0f, bx + 70.0f, cy + 18.0f);
        m_btnNext = D2D1::RectF(bx + 74.0f, cy - 16.0f, bx + 104.0f, cy + 16.0f);

        auto drawBtnBg = [&](const D2D1_RECT_F& r, LockButton id, bool primaryBtn) {
            bool hot = (m_hoveredBtn == id);
            if (primaryBtn) {
                m_brush->SetColor(accent);
                m_brush->SetOpacity((hot ? 0.98f : 0.84f) * alpha);
                m_d2dContext->FillEllipse(
                    D2D1::Ellipse({ (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f }, 17.0f, 17.0f),
                    m_brush.Get());
            } else if (hot) {
                m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
                m_brush->SetOpacity(0.14f * alpha);
                m_d2dContext->FillEllipse(
                    D2D1::Ellipse({ (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f }, 14.0f, 14.0f),
                    m_brush.Get());
            }
        };

        auto drawTriangle = [&](D2D1_POINT_2F p0, D2D1_POINT_2F p1, D2D1_POINT_2F p2, D2D1_COLOR_F col, float a) {
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
                sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(p1);
                sink->AddLine(p2);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                m_brush->SetColor(col);
                m_brush->SetOpacity(a);
                m_d2dContext->FillGeometry(geo.Get(), m_brush.Get());
            }
        };

        // Previous icon
        drawBtnBg(m_btnPrev, LockButton::Prev, false);
        float px = (m_btnPrev.left + m_btnPrev.right) * 0.5f;
        m_brush->SetColor(D2D1::ColorF(0.95f, 0.96f, 1.0f, 1.0f));
        m_brush->SetOpacity(0.92f * alpha);
        m_d2dContext->FillRectangle(D2D1::RectF(px - 6.0f, cy - 5.5f, px - 4.0f, cy + 5.5f), m_brush.Get());
        drawTriangle({ px - 3.0f, cy }, { px + 5.5f, cy - 5.5f }, { px + 5.5f, cy + 5.5f },
                     D2D1::ColorF(0.95f, 0.96f, 1.0f, 1.0f), 0.92f * alpha);

        // Play / Pause icon
        drawBtnBg(m_btnPlay, LockButton::PlayPause, true);
        float mx = (m_btnPlay.left + m_btnPlay.right) * 0.5f;
        D2D1_COLOR_F iconCol = D2D1::ColorF(0.05f, 0.06f, 0.08f, 1.0f);
        if (p.isPlaying) {
            m_brush->SetColor(iconCol);
            m_brush->SetOpacity(alpha);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 4.5f, cy - 6.0f, mx - 1.5f, cy + 6.0f), 1.0f, 1.0f), m_brush.Get());
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx + 1.5f, cy - 6.0f, mx + 4.5f, cy + 6.0f), 1.0f, 1.0f), m_brush.Get());
        } else {
            drawTriangle({ mx - 4.0f, cy - 6.5f }, { mx + 6.5f, cy }, { mx - 4.0f, cy + 6.5f }, iconCol, alpha);
        }

        // Next icon
        drawBtnBg(m_btnNext, LockButton::Next, false);
        float nx = (m_btnNext.left + m_btnNext.right) * 0.5f;
        m_brush->SetColor(D2D1::ColorF(0.95f, 0.96f, 1.0f, 1.0f));
        m_brush->SetOpacity(0.92f * alpha);
        m_d2dContext->FillRectangle(D2D1::RectF(nx + 4.0f, cy - 5.5f, nx + 6.0f, cy + 5.5f), m_brush.Get());
        drawTriangle({ nx + 3.0f, cy }, { nx - 5.5f, cy - 5.5f }, { nx - 5.5f, cy + 5.5f },
                     D2D1::ColorF(0.95f, 0.96f, 1.0f, 1.0f), 0.92f * alpha);
    }
}

void AmbientLockOverlay::drawTelemetryPill(const AmbientLockRenderParams& p,
                                           float cx, float cy, D2D1_COLOR_F accent, float alpha) {
    if (!p.showTelemetry || !m_pillFmt) return;

    wchar_t buf[96] = {};
    if (p.telemetry.hasGpu) {
        std::swprintf(buf, ARRAYSIZE(buf), L"CPU %d%%   \x2022   RAM %d%%   \x2022   GPU %d%%",
            static_cast<int>(std::round(p.telemetry.cpuPct)),
            static_cast<int>(std::round(p.telemetry.ramPct)),
            static_cast<int>(std::round(p.telemetry.gpuPct)));
    } else {
        std::swprintf(buf, ARRAYSIZE(buf), L"CPU %d%%   \x2022   RAM %d%%   \x2022   GPU N/A",
            static_cast<int>(std::round(p.telemetry.cpuPct)),
            static_cast<int>(std::round(p.telemetry.ramPct)));
    }

    D2D1_RECT_F pill = D2D1::RectF(cx - 148.0f, cy - 16.0f, cx + 148.0f, cy + 16.0f);
    m_brush->SetColor(D2D1::ColorF(0.06f, 0.065f, 0.09f, 1.0f));
    m_brush->SetOpacity(0.70f * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 16.0f, 16.0f), m_brush.Get());

    m_brush->SetColor(accent);
    m_brush->SetOpacity(0.26f * alpha);
    m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(pill, 16.0f, 16.0f), m_brush.Get(), 1.0f);

    m_brush->SetColor(D2D1::ColorF(0.86f, 0.90f, 0.96f, 1.0f));
    m_brush->SetOpacity(0.92f * alpha);
    m_d2dContext->DrawTextW(buf, static_cast<UINT32>(std::wcslen(buf)), m_pillFmt.Get(), pill, m_brush.Get());
}

void AmbientLockOverlay::drawStatusRow(const AmbientLockRenderParams& p,
                                       float cx, float cy, D2D1_COLOR_F accent, float alpha) {
    if (!m_pillFmt) return;
    std::wstring status;
    if (p.hasWeather && !p.weatherLabel.empty()) {
        status += p.weatherLabel;
    }
    if (p.hasBattery) {
        if (!status.empty()) status += L"   \x2022   ";
        status += std::to_wstring(p.batteryPercent) + L"%";
        if (p.batteryCharging) status += L" Charging";
    }
    if (status.empty()) return;

    D2D1_RECT_F pill = D2D1::RectF(cx - 160.0f, cy - 15.0f, cx + 160.0f, cy + 15.0f);
    m_brush->SetColor(D2D1::ColorF(0.06f, 0.065f, 0.09f, 1.0f));
    m_brush->SetOpacity(0.62f * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(pill, 15.0f, 15.0f), m_brush.Get());

    m_brush->SetColor(accent);
    m_brush->SetOpacity(0.20f * alpha);
    m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(pill, 15.0f, 15.0f), m_brush.Get(), 0.9f);

    m_brush->SetColor(D2D1::ColorF(0.82f, 0.86f, 0.94f, 1.0f));
    m_brush->SetOpacity(0.88f * alpha);
    m_d2dContext->DrawTextW(status.c_str(), static_cast<UINT32>(status.size()), m_pillFmt.Get(), pill, m_brush.Get());
}

void AmbientLockOverlay::drawUnlockPill(float cx, float cy, float alpha) {
    if (!m_smallFmt) return;
    m_btnUnlock = D2D1::RectF(cx - 72.0f, cy - 14.0f, cx + 72.0f, cy + 14.0f);
    bool hot = (m_hoveredBtn == LockButton::Unlock);

    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_brush->SetOpacity((hot ? 0.16f : 0.07f) * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(m_btnUnlock, 14.0f, 14.0f), m_brush.Get());

    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_brush->SetOpacity((hot ? 0.34f : 0.14f) * alpha);
    m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(m_btnUnlock, 14.0f, 14.0f), m_brush.Get(), 0.9f);

    const wchar_t* hint = m_interactive ? L"Unlock  (Esc)" : L"Click or press key";
    m_brush->SetColor(D2D1::ColorF(0.82f, 0.86f, 0.94f, 1.0f));
    m_brush->SetOpacity((hot ? 0.96f : 0.68f) * alpha);
    m_d2dContext->DrawTextW(hint, static_cast<UINT32>(std::wcslen(hint)), m_smallFmt.Get(), m_btnUnlock, m_brush.Get());
}

void AmbientLockOverlay::render(const AmbientLockRenderParams& p) {
    if (!m_hwnd || !m_d2dContext || !m_swapChain) return;

    m_interactive = p.interactiveMode;
    const float dt = std::clamp(p.dt, 0.0005f, 0.05f);
    const float targetAlpha = m_active ? 1.0f : 0.0f;
    m_fadeAlpha = expSmooth(m_fadeAlpha, targetAlpha, m_active ? 8.5f : 10.0f, dt);

    if (m_fadeAlpha < 0.005f && !m_active) {
        m_fadeAlpha = 0.0f;
        if (m_visible) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_visible = false;
        }
        return;
    }

    // Reset hit rects before layout
    m_btnPrev = m_btnPlay = m_btnNext = m_btnUnlock = D2D1::RectF(0, 0, 0, 0);

    D2D1_COLOR_F c1, c2;
    resolvePalette(p, c1, c2);

    // Subtle OLED burn-in drift
    float driftX = p.burnInShift ? std::sin(p.animTime * 0.08f) * 14.0f : 0.0f;
    float driftY = p.burnInShift ? std::cos(p.animTime * 0.06f) * 10.0f : 0.0f;

    m_d2dContext->BeginDraw();
    m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    drawBackdrop(p, c1, c2, m_fadeAlpha);

    // Layout geometry per preset
    ClockRenderParams cp;
    cp.style       = p.clockStyle;
    cp.use24Hour   = p.use24Hour;
    cp.showSeconds = p.showSeconds;
    cp.showDate    = p.showDate;
    cp.primary     = c1;
    cp.secondary   = c2;
    cp.alpha       = m_fadeAlpha;
    cp.animTime    = p.animTime;

    if (p.layoutPreset == LockLayoutPreset::EditorialSplit) {
        cp.cx    = m_logW * 0.28f + driftX;
        cp.cy    = m_logH * 0.46f + driftY;
        cp.scale = p.clockScale;
        m_clock.draw(cp);

        float rightCx = m_logW * 0.72f + driftX;
        float rightCy = m_logH * 0.46f + driftY;
        if (p.showMedia && p.hasMedia) {
            D2D1_RECT_F card = D2D1::RectF(rightCx - 220.0f, rightCy - 48.0f, rightCx + 220.0f, rightCy + 48.0f);
            drawMediaCard(p, card, c1, m_fadeAlpha);
            drawTelemetryPill(p, rightCx, card.bottom + 30.0f, c1, m_fadeAlpha);
            drawStatusRow(p, rightCx, card.bottom + 70.0f, c2, m_fadeAlpha);
        } else {
            drawTelemetryPill(p, rightCx, rightCy - 18.0f, c1, m_fadeAlpha);
            drawStatusRow(p, rightCx, rightCy + 24.0f, c2, m_fadeAlpha);
        }
        drawUnlockPill(m_logW * 0.5f, m_logH - 42.0f, m_fadeAlpha);
    } else if (p.layoutPreset == LockLayoutPreset::MinimalCorner) {
        cp.cx    = 230.0f + driftX;
        cp.cy    = 155.0f + driftY;
        cp.scale = std::clamp(p.clockScale * 0.78f, 0.55f, 1.15f);
        m_clock.draw(cp);

        if (p.showMedia && p.hasMedia) {
            D2D1_RECT_F card = D2D1::RectF(48.0f + driftX, m_logH - 148.0f + driftY,
                                           478.0f + driftX, m_logH - 52.0f + driftY);
            drawMediaCard(p, card, c1, m_fadeAlpha);
        }
        drawTelemetryPill(p, m_logW - 196.0f + driftX, 82.0f + driftY, c1, m_fadeAlpha);
        drawStatusRow(p, m_logW - 196.0f + driftX, 122.0f + driftY, c2, m_fadeAlpha);
        drawUnlockPill(m_logW - 118.0f, m_logH - 42.0f, m_fadeAlpha);
    } else {
        // Classic Center
        cp.cx    = m_logW * 0.5f + driftX;
        cp.cy    = m_logH * 0.34f + driftY;
        cp.scale = p.clockScale;
        m_clock.draw(cp);

        float midX = m_logW * 0.5f + driftX;
        float nextY = m_logH * 0.62f + driftY;
        if (p.showMedia && p.hasMedia) {
            D2D1_RECT_F card = D2D1::RectF(midX - 230.0f, nextY - 48.0f, midX + 230.0f, nextY + 48.0f);
            drawMediaCard(p, card, c1, m_fadeAlpha);
            nextY = card.bottom + 32.0f;
        }
        if (p.showTelemetry) {
            drawTelemetryPill(p, midX, nextY, c1, m_fadeAlpha);
            nextY += 38.0f;
        }
        drawStatusRow(p, midX, nextY, c2, m_fadeAlpha);
        drawUnlockPill(m_logW * 0.5f, m_logH - 42.0f, m_fadeAlpha);
    }

    m_d2dContext->EndDraw();
    m_swapChain->Present(0, 0);
}

void AmbientLockOverlay::shutdown() {
    m_liveLyrics.shutdown();
    m_clock.shutdown();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_albumArt.Reset();
    m_dcompVisual.Reset();
    m_dcompTarget.Reset();
    m_dcompDevice.Reset();
    m_wicFactory.Reset();
    m_smallFmt.Reset();
    m_pillFmt.Reset();
    m_artistFmt.Reset();
    m_titleFmt.Reset();
    m_dwrite.Reset();
    m_roundStroke.Reset();
    m_brush.Reset();
    m_d2dTarget.Reset();
    m_d2dContext.Reset();
    m_d2dDevice.Reset();
    m_d2dFactory.Reset();
    m_swapChain.Reset();
    m_dxgiDevice.Reset();
    m_d3dDevice.Reset();
    m_active = false;
    m_visible = false;
}