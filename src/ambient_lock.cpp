#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "ambient_lock.hpp"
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

bool AmbientLockOverlay::initialize(HINSTANCE hInstance, const RECT& monitorRect, float dpi) {
    if (!hInstance) hInstance = GetModuleHandleW(nullptr);
    if (dpi < 48.0f) dpi = 96.0f;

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
        exStyle, kAmbientLockClassName, L"Viz-Notch Ambient Lock", WS_POPUP,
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
    return true;
}

bool AmbientLockOverlay::createDeviceResources() {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                 levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                 &m_d3dDevice, nullptr, nullptr))) {
        return false;
    }

    if (FAILED(m_d3dDevice.As(&m_dxgiDevice))) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf()))) return false;
    if (FAILED(m_d2dFactory->CreateDevice(m_dxgiDevice.Get(), &m_d2dDevice))) return false;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext))) return false;

    m_d2dContext->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &m_brush);

    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf())))) {
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            15.0f, L"en-US", &m_titleFmt);
        setEllipsis(m_dwrite.Get(), m_titleFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            13.0f, L"en-US", &m_subFmt);
        setEllipsis(m_dwrite.Get(), m_subFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            12.0f, L"en-US", &m_hintFmt);
        if (m_hintFmt) {
            m_hintFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_hintFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }

        m_clock.initialize(m_d2dFactory.Get(), m_d2dContext.Get(), m_dwrite.Get());
    }

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&m_wicFactory));
    return true;
}

bool AmbientLockOverlay::createSwapChain(UINT physW, UINT physH, float dpi) {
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

    if (FAILED(DCompositionCreateDevice(m_dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)))) return false;
    if (FAILED(m_dcompDevice->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget))) return false;
    if (FAILED(m_dcompDevice->CreateVisual(&m_dcompVisual))) return false;

    m_dcompVisual->SetContent(m_swapChain.Get());
    m_dcompTarget->SetRoot(m_dcompVisual.Get());
    m_dcompDevice->Commit();
    return true;
}

bool AmbientLockOverlay::resizeSwapChain(UINT physW, UINT physH, float dpi) {
    if (!m_swapChain || !m_d2dContext) return false;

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
    if (!m_hwnd || m_active) return;
    m_active = true;
    m_activatedTickMs = GetTickCount64();
    GetCursorPos(&m_activateCursor);

    ShowWindow(m_hwnd, SW_SHOW);
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(m_hwnd);
    m_visible = true;
}

void AmbientLockOverlay::dismiss() {
    m_active = false;
}

void AmbientLockOverlay::resolveThemeColors(const AmbientLockRenderParams& p,
                                            D2D1_COLOR_F& c1, D2D1_COLOR_F& c2) const {
    switch (p.colorTheme) {
    case 1:  c1 = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f); c2 = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f); return;
    case 2:  c1 = D2D1::ColorF(0.05f, 0.92f, 1.00f, 1.0f); c2 = D2D1::ColorF(1.00f, 0.16f, 0.72f, 1.0f); return;
    case 3:  c1 = D2D1::ColorF(1.00f, 0.34f, 0.24f, 1.0f); c2 = D2D1::ColorF(1.00f, 0.72f, 0.18f, 1.0f); return;
    case 4:  c1 = D2D1::ColorF(0.14f, 0.92f, 0.56f, 1.0f); c2 = D2D1::ColorF(0.10f, 0.68f, 0.96f, 1.0f); return;
    case 5:  c1 = D2D1::ColorF(0.82f, 0.86f, 0.94f, 1.0f); c2 = D2D1::ColorF(0.55f, 0.60f, 0.72f, 1.0f); return;
    case 6:  c1 = D2D1::ColorF(0.42f, 0.28f, 0.96f, 1.0f); c2 = D2D1::ColorF(0.92f, 0.24f, 0.68f, 1.0f); return;
    case 7:  c1 = D2D1::ColorF(1.00f, 0.52f, 0.14f, 1.0f); c2 = D2D1::ColorF(1.00f, 0.84f, 0.32f, 1.0f); return;
    case 8:  c1 = D2D1::ColorF(0.95f, 0.72f, 0.44f, 1.0f); c2 = D2D1::ColorF(0.58f, 0.78f, 1.00f, 1.0f); return;
    case 9:  c1 = D2D1::ColorF(0.96f, 0.34f, 0.14f, 1.0f); c2 = D2D1::ColorF(1.00f, 0.78f, 0.56f, 1.0f); return;
    case 10: c1 = D2D1::ColorF(0.46f, 0.84f, 1.00f, 1.0f); c2 = D2D1::ColorF(0.94f, 0.97f, 1.00f, 1.0f); return;
    case 11: c1 = D2D1::ColorF(0.96f, 0.68f, 0.24f, 1.0f); c2 = D2D1::ColorF(1.00f, 0.92f, 0.76f, 1.0f); return;
    default:
        if (p.hasMedia) {
            c1 = p.albumAccent;
            c2 = D2D1::ColorF(
                std::clamp(1.0f - c1.r * 0.55f + 0.16f, 0.18f, 1.0f),
                std::clamp(1.0f - c1.g * 0.45f + 0.14f, 0.18f, 1.0f),
                std::clamp(1.0f - c1.b * 0.35f + 0.22f, 0.24f, 1.0f), 1.0f);
        } else {
            c1 = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f);
            c2 = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f);
        }
        return;
    }
}

void AmbientLockOverlay::render(const AmbientLockRenderParams& p) {
    if (!m_hwnd || !m_d2dContext || !m_swapChain) return;

    const float dt = std::clamp(p.dt, 0.0005f, 0.05f);
    const float targetAlpha = m_active ? 1.0f : 0.0f;
    m_fadeAlpha = expSmooth(m_fadeAlpha, targetAlpha, m_active ? 5.5f : 12.0f, dt);

    if (m_fadeAlpha < 0.005f) {
        m_fadeAlpha = 0.0f;
        if (m_visible) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_visible = false;
        }
        return;
    }

    D2D1_COLOR_F c1, c2;
    resolveThemeColors(p, c1, c2);

    // Subtle OLED burn-in drift (±18 px over ~2 minutes)
    const float driftX = p.burnInShift ? (18.0f * std::sin(p.animTime * 0.045f)) : 0.0f;
    const float driftY = p.burnInShift ? (12.0f * std::cos(p.animTime * 0.037f)) : 0.0f;

    m_d2dContext->BeginDraw();
    // Deep obsidian fullscreen canvas
    m_d2dContext->Clear(D2D1::ColorF(0.012f * m_fadeAlpha, 0.014f * m_fadeAlpha, 0.020f * m_fadeAlpha, 0.97f * m_fadeAlpha));

    // Soft ambient cosmic glow orbs
    auto drawGlow = [&](float x, float y, float rx, float ry, D2D1_COLOR_F col, float a) {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, D2D1::ColorF(col.r, col.g, col.b, a * m_fadeAlpha) },
            { 0.50f, D2D1::ColorF(col.r, col.g, col.b, a * 0.32f * m_fadeAlpha) },
            { 1.00f, D2D1::ColorF(col.r, col.g, col.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 3, &sc)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ x, y }, { 0.0f, 0.0f }, rx, ry), sc.Get(), &br))) {
            m_d2dContext->FillEllipse(D2D1::Ellipse({ x, y }, rx, ry), br.Get());
        }
    };

    float orbR = std::min(m_logW, m_logH) * 0.44f;
    drawGlow(m_logW * (0.36f + 0.06f * std::sin(p.animTime * 0.14f)),
             m_logH * (0.44f + 0.05f * std::cos(p.animTime * 0.11f)),
             orbR * 1.15f, orbR * 0.85f, c1, 0.22f);
    drawGlow(m_logW * (0.64f + 0.06f * std::cos(p.animTime * 0.12f + 1.4f)),
             m_logH * (0.56f + 0.05f * std::sin(p.animTime * 0.13f)),
             orbR * 1.05f, orbR * 0.82f, c2, 0.18f);

    // Primary Clock Face
    ClockRenderParams cp;
    cp.style       = p.clockStyle;
    cp.cx          = m_logW * 0.5f + driftX;
    cp.cy          = m_logH * 0.43f + driftY;
    cp.scale       = std::clamp(p.clockScale, 0.70f, 1.50f);
    cp.alpha       = m_fadeAlpha;
    cp.use24Hour   = p.use24Hour;
    cp.showSeconds = p.showSeconds;
    cp.showDate    = p.showDate;
    cp.primary     = c1;
    cp.secondary   = c2;
    cp.animTime    = p.animTime;
    m_clock.draw(cp);

    // Compact Now Playing Glass Pill below clock
    if (p.showMedia && p.hasMedia) {
        const float cardW = 360.0f;
        const float cardH = 74.0f;
        const float cx = m_logW * 0.5f + driftX;
        const float top = m_logH * 0.72f + driftY;
        D2D1_RECT_F card = D2D1::RectF(cx - cardW * 0.5f, top, cx + cardW * 0.5f, top + cardH);

        m_brush->SetColor(D2D1::ColorF(0.06f, 0.065f, 0.09f, 1.0f));
        m_brush->SetOpacity(0.76f * m_fadeAlpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(card, 18.0f, 18.0f), m_brush.Get());

        m_brush->SetColor(c1);
        m_brush->SetOpacity(0.24f * m_fadeAlpha);
        m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(card, 18.0f, 18.0f), m_brush.Get(), 1.0f);

        float textLeft = card.left + 16.0f;
        if (m_albumArt) {
            float artSz = 50.0f;
            D2D1_RECT_F artR = D2D1::RectF(card.left + 12.0f, card.top + 12.0f,
                                           card.left + 12.0f + artSz, card.top + 12.0f + artSz);
            ComPtr<ID2D1BitmapBrush> bmpBr;
            if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(m_albumArt.Get(), &bmpBr))) {
                auto bsz = m_albumArt->GetSize();
                bmpBr->SetTransform(
                    D2D1::Matrix3x2F::Scale(artSz / bsz.width, artSz / bsz.height) *
                    D2D1::Matrix3x2F::Translation(artR.left, artR.top));
                bmpBr->SetOpacity(m_fadeAlpha);
                m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(artR, 10.0f, 10.0f), bmpBr.Get());
            }
            textLeft = artR.right + 14.0f;
        }

        if (m_titleFmt && m_subFmt) {
            m_brush->SetColor(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f));
            m_brush->SetOpacity(m_fadeAlpha);
            m_d2dContext->DrawTextW(p.title.c_str(), static_cast<UINT32>(p.title.size()),
                m_titleFmt.Get(), D2D1::RectF(textLeft, card.top + 12.0f, card.right - 16.0f, card.top + 34.0f),
                m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

            m_brush->SetColor(D2D1::ColorF(0.68f, 0.72f, 0.80f, 1.0f));
            m_brush->SetOpacity(0.90f * m_fadeAlpha);
            m_d2dContext->DrawTextW(p.artist.c_str(), static_cast<UINT32>(p.artist.size()),
                m_subFmt.Get(), D2D1::RectF(textLeft, card.top + 33.0f, card.right - 16.0f, card.top + 52.0f),
                m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        if (p.durationMs > 0) {
            float prog = std::clamp(static_cast<float>(p.positionMs) / static_cast<float>(p.durationMs), 0.0f, 1.0f);
            D2D1_RECT_F rail = D2D1::RectF(textLeft, card.bottom - 12.0f, card.right - 16.0f, card.bottom - 9.0f);
            m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
            m_brush->SetOpacity(0.16f * m_fadeAlpha);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, 1.5f, 1.5f), m_brush.Get());

            float fillR = rail.left + (rail.right - rail.left) * prog;
            if (fillR > rail.left + 2.0f) {
                m_brush->SetColor(c1);
                m_brush->SetOpacity(0.92f * m_fadeAlpha);
                m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(rail.left, rail.top, fillR, rail.bottom), 1.5f, 1.5f), m_brush.Get());
            }
        }
    }

    // Compact status line (Weather + Battery) + dismiss hint
    if (m_hintFmt) {
        std::wstring status;
        if (p.hasWeather && !p.weatherLabel.empty()) {
            status += p.weatherLabel;
        }
        if (p.hasBattery) {
            if (!status.empty()) status += L"   \x2022   ";
            status += L"Battery " + std::to_wstring(p.batteryPercent) + L"%";
            if (p.batteryCharging) status += L" (Charging)";
        }
        if (!status.empty()) {
            m_brush->SetColor(D2D1::ColorF(0.74f, 0.78f, 0.86f, 1.0f));
            m_brush->SetOpacity(0.75f * m_fadeAlpha);
            m_d2dContext->DrawTextW(status.c_str(), static_cast<UINT32>(status.size()),
                m_hintFmt.Get(), D2D1::RectF(0.0f, m_logH - 68.0f + driftY, m_logW, m_logH - 46.0f + driftY),
                m_brush.Get());
        }

        m_brush->SetColor(D2D1::ColorF(0.55f, 0.59f, 0.68f, 1.0f));
        m_brush->SetOpacity(0.48f * m_fadeAlpha);
        const wchar_t* hint = L"Move mouse or press any key to wake";
        m_d2dContext->DrawTextW(hint, static_cast<UINT32>(std::wcslen(hint)),
            m_hintFmt.Get(), D2D1::RectF(0.0f, m_logH - 38.0f, m_logW, m_logH - 18.0f), m_brush.Get());
    }

    m_d2dContext->EndDraw();
    m_swapChain->Present(0, 0);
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

LRESULT AmbientLockOverlay::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (m_active && (GetTickCount64() - m_activatedTickMs) > 350) {
            dismiss();
        }
        return 0;
    case WM_MOUSEMOVE:
        if (m_active && (GetTickCount64() - m_activatedTickMs) > 450) {
            POINT pt = {};
            if (GetCursorPos(&pt)) {
                int dx = std::abs(pt.x - m_activateCursor.x);
                int dy = std::abs(pt.y - m_activateCursor.y);
                if (dx > 18 || dy > 18) {
                    dismiss();
                }
            }
        }
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

void AmbientLockOverlay::shutdown() {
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
    m_hintFmt.Reset();
    m_subFmt.Reset();
    m_titleFmt.Reset();
    m_dwrite.Reset();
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