#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "beat_glow.hpp"
#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr wchar_t kBeatGlowClassName[] = L"VizNotchBeatGlowClass";
    constexpr float kTwoPi = 6.283185307f;

    LRESULT CALLBACK beatGlowWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    float expSmooth(float current, float target, float ratePerSec, float dt) {
        float k = 1.0f - std::exp(-ratePerSec * std::clamp(dt, 0.0005f, 0.05f));
        return current + (target - current) * k;
    }

    D2D1_COLOR_F hsvToColor(float hDeg, float s, float v, float a = 1.0f) {
        float h = std::fmod(hDeg, 360.0f);
        if (h < 0.0f) h += 360.0f;
        float c = v * s;
        float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
        float m = v - c;
        float r = 0, g = 0, b = 0;
        if (h < 60.0f)       { r = c; g = x; b = 0; }
        else if (h < 120.0f) { r = x; g = c; b = 0; }
        else if (h < 180.0f) { r = 0; g = c; b = x; }
        else if (h < 240.0f) { r = 0; g = x; b = c; }
        else if (h < 300.0f) { r = x; g = 0; b = c; }
        else                 { r = c; g = 0; b = x; }
        return D2D1::ColorF(r + m, g + m, b + m, a);
    }

    D2D1_COLOR_F complementColor(D2D1_COLOR_F c) {
        return D2D1::ColorF(
            std::clamp(1.0f - c.r * 0.65f + 0.15f, 0.15f, 1.0f),
            std::clamp(1.0f - c.g * 0.55f + 0.10f, 0.15f, 1.0f),
            std::clamp(1.0f - c.b * 0.45f + 0.20f, 0.25f, 1.0f),
            1.0f);
    }
}

bool BeatGlowOverlay::initialize(HINSTANCE hInstance, const RECT& monitorRect) {
    if (!hInstance) hInstance = GetModuleHandleW(nullptr);

    WNDCLASSEXW existing = {};
    if (!GetClassInfoExW(hInstance, kBeatGlowClassName, &existing)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = beatGlowWndProc;
        wc.hInstance = hInstance;
        wc.lpszClassName = kBeatGlowClassName;
        RegisterClassExW(&wc);
    }

    int w = std::max(1, static_cast<int>(monitorRect.right - monitorRect.left));
    int h = std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top));

    DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP |
                    WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;

    m_hwnd = CreateWindowExW(
        exStyle, kBeatGlowClassName, L"Viz-Notch Beat Glow", WS_POPUP,
        monitorRect.left, monitorRect.top, w, h,
        nullptr, nullptr, hInstance, nullptr);
    if (!m_hwnd) return false;

    if (!createDeviceResources()) return false;
    if (!createSwapChain(static_cast<UINT>(w), static_cast<UINT>(h))) return false;

    m_width = static_cast<UINT>(w);
    m_height = static_cast<UINT>(h);
    m_visible = false;
    return true;
}

bool BeatGlowOverlay::createDeviceResources() {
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

    if (FAILED(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &m_solidBrush))) {
        return false;
    }

    D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND, 4.0f, D2D1_DASH_STYLE_SOLID, 0.0f);
    m_d2dFactory->CreateStrokeStyle(props, nullptr, 0, &m_roundJoinStyle);

    return true;
}

bool BeatGlowOverlay::createSwapChain(UINT physW, UINT physH) {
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
        96.0f, 96.0f);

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

bool BeatGlowOverlay::resizeSwapChain(UINT physW, UINT physH) {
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
        96.0f, 96.0f);

    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_d2dTarget))) {
        return false;
    }
    m_d2dContext->SetTarget(m_d2dTarget.Get());
    m_width = physW;
    m_height = physH;
    return true;
}

void BeatGlowOverlay::setMonitorRect(const RECT& monitorRect) {
    if (!m_hwnd) return;
    UINT w = static_cast<UINT>(std::max(1, static_cast<int>(monitorRect.right - monitorRect.left)));
    UINT h = static_cast<UINT>(std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top)));

    SetWindowPos(m_hwnd, HWND_TOPMOST,
                 monitorRect.left, monitorRect.top,
                 static_cast<int>(w), static_cast<int>(h),
                 SWP_NOACTIVATE);

    if (w != m_width || h != m_height) {
        resizeSwapChain(w, h);
    }
}

ComPtr<ID2D1PathGeometry> BeatGlowOverlay::buildPerimeterPath(
    const NotchOutlineParams& notch, bool outlineNotch, float inset) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(m_d2dFactory->CreatePathGeometry(&path))) return nullptr;
    if (FAILED(path->Open(&sink))) return nullptr;

    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);
    const float L = inset;
    const float T = inset;
    const float R = w - inset;
    const float B = h - inset;

    const float effectiveNotchH = notch.height + notch.offsetY;
    const bool traceNotch = outlineNotch && notch.visible && notch.width > 30.0f && effectiveNotchH > T + 3.0f;

    sink->BeginFigure({ L, T }, D2D1_FIGURE_BEGIN_HOLLOW);

    if (traceNotch) {
        const float cx   = std::clamp(notch.centerX, L + 60.0f, R - 60.0f);
        const float nw   = std::min(notch.width, (R - L) - 80.0f);
        const float xL   = cx - nw * 0.5f;
        const float xR   = cx + nw * 0.5f;
        const float nBot = std::min(B - 20.0f, effectiveNotchH);
        const float earR = std::clamp(notch.earRadius, 0.0f, (nBot - T) * 0.45f);
        const float botR = std::clamp(notch.bottomRadius, 0.0f,
                                      std::max(0.0f, std::min(nw * 0.45f, (nBot - T) - earR - 0.5f)));

        // Top edge -> left ear -> dip around notch -> right ear -> top-right
        sink->AddLine({ xL - earR, T });
        if (earR > 0.5f) {
            sink->AddArc(D2D1::ArcSegment({ xL, T + earR }, D2D1::SizeF(earR, earR), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        }
        sink->AddLine({ xL, nBot - botR });
        if (botR > 0.5f) {
            sink->AddArc(D2D1::ArcSegment({ xL + botR, nBot }, D2D1::SizeF(botR, botR), 0.0f,
                D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        }
        sink->AddLine({ xR - botR, nBot });
        if (botR > 0.5f) {
            sink->AddArc(D2D1::ArcSegment({ xR, nBot - botR }, D2D1::SizeF(botR, botR), 0.0f,
                D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        }
        sink->AddLine({ xR, T + earR });
        if (earR > 0.5f) {
            sink->AddArc(D2D1::ArcSegment({ xR + earR, T }, D2D1::SizeF(earR, earR), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        }
    }

    sink->AddLine({ R, T });
    sink->AddLine({ R, B });
    sink->AddLine({ L, B });
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return path;
}

void BeatGlowOverlay::resolveThemeColors(const BeatGlowRenderParams& p,
                                         D2D1_COLOR_F& outPrimary, D2D1_COLOR_F& outSecondary) const {
    switch (p.colorTheme) {
    case 1: // Cyber Neon
        outPrimary   = D2D1::ColorF(0.05f, 0.92f, 1.00f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.16f, 0.72f, 1.0f);
        return;
    case 2: // Sunset
        outPrimary   = D2D1::ColorF(1.00f, 0.34f, 0.24f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.78f, 0.18f, 1.0f);
        return;
    case 3: // Emerald Pulse
        outPrimary   = D2D1::ColorF(0.16f, 0.96f, 0.58f, 1.0f);
        outSecondary = D2D1::ColorF(0.12f, 0.72f, 1.00f, 1.0f);
        return;
    case 4: // Rainbow Cycle
        outPrimary   = hsvToColor(p.animTime * 42.0f, 0.88f, 1.0f);
        outSecondary = hsvToColor(p.animTime * 42.0f + 135.0f, 0.88f, 1.0f);
        return;
    default: // Album Art
        if (p.hasMedia) {
            outPrimary = p.albumAccent;
            outSecondary = complementColor(p.albumAccent);
        } else {
            outPrimary   = hsvToColor(195.0f + 35.0f * std::sin(p.animTime * 0.6f), 0.78f, 1.0f);
            outSecondary = hsvToColor(265.0f + 35.0f * std::cos(p.animTime * 0.5f), 0.78f, 1.0f);
        }
        return;
    }
}

void BeatGlowOverlay::strokeLayeredBloom(ID2D1Geometry* path, ID2D1Brush* brush,
                                         float coreW, float baseAlpha, ID2D1StrokeStyle* style) {
    // 4-pass soft bloom -> hot neon core
    const float widths[4] = { coreW * 3.8f, coreW * 2.2f, coreW * 1.25f, std::max(1.4f, coreW * 0.55f) };
    const float alphas[4] = { 0.11f,        0.22f,        0.48f,         0.92f };

    for (int i = 0; i < 4; ++i) {
        brush->SetOpacity(std::clamp(baseAlpha * alphas[i], 0.0f, 1.0f));
        m_d2dContext->DrawGeometry(path, brush, widths[i], style);
    }
}

void BeatGlowOverlay::render(const BeatGlowRenderParams& p) {
    if (!m_hwnd || !m_d2dContext || !m_swapChain) return;

    const float dt = std::clamp(p.dt, 0.0005f, 0.05f);
    const bool enabled = (p.style != BeatGlowStyle::Off) && !p.forceHide;

    // Framerate-independent fluid smoothing (fast attack, silky release)
    const float tgtEnergy = enabled ? p.energy : 0.0f;
    const float tgtBass   = enabled ? p.bass   : 0.0f;
    const float tgtBeat   = enabled ? p.beat   : 0.0f;

    m_energySmooth = expSmooth(m_energySmooth, tgtEnergy, (tgtEnergy > m_energySmooth) ? 24.0f : 6.0f, dt);
    m_bassSmooth   = expSmooth(m_bassSmooth,   tgtBass,   (tgtBass   > m_bassSmooth)   ? 28.0f : 7.0f, dt);
    m_beatSmooth   = expSmooth(m_beatSmooth,   tgtBeat,   (tgtBeat   > m_beatSmooth)   ? 36.0f : 8.5f, dt);

    const float combined = std::clamp((m_energySmooth * 0.45f + m_bassSmooth * 0.40f + m_beatSmooth * 0.75f) * p.reactivity, 0.0f, 1.25f);
    const float targetVis = (enabled && (combined > 0.015f || p.energy > 0.008f)) ? 1.0f : 0.0f;
    m_visAlpha = expSmooth(m_visAlpha, targetVis, (targetVis > m_visAlpha) ? 14.0f : 4.5f, dt);

    if (m_visAlpha < 0.005f) {
        m_visAlpha = 0.0f;
        if (m_visible) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_visible = false;
        }
        return;
    }

    if (!m_visible) {
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        // Keep the notch window cleanly above the glow overlay
        if (p.notchHwnd) {
            SetWindowPos(p.notchHwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        m_visible = true;
    }

    // Advance continuous travel & fluid swirl phases (beat smoothly accelerates motion)
    const float travelSpeed = 0.14f + 0.34f * m_energySmooth + 0.58f * m_beatSmooth * p.reactivity;
    m_travelPhase = std::fmod(m_travelPhase + travelSpeed * dt, 1.0f);
    m_flowAngle   = std::fmod(m_flowAngle + (0.65f + 2.4f * m_beatSmooth) * dt, kTwoPi);

    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);
    const float baseThickness = std::clamp(p.thicknessPx, 2.0f, 28.0f);
    const float dynThickness  = baseThickness * (0.65f + 0.55f * std::min(combined, 1.0f));
    const float masterAlpha   = std::clamp(p.opacity * m_visAlpha * (0.28f + 0.72f * std::min(combined, 1.0f)), 0.0f, 1.0f);

    auto path = buildPerimeterPath(p.notch, p.outlineNotch, 1.5f);
    if (!path) return;

    float perimeter = 2.0f * (w + h);
    path->ComputeLength(nullptr, &perimeter);
    perimeter = std::max(perimeter, 100.0f);

    D2D1_COLOR_F primaryCol, secondaryCol;
    resolveThemeColors(p, primaryCol, secondaryCol);

    m_d2dContext->BeginDraw();
    m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    auto makeCustomDash = [&](float dashPx, float gapPx, float offsetPx, float strokeW) -> ComPtr<ID2D1StrokeStyle> {
        float sw = std::max(1.0f, strokeW);
        float dashes[2] = { std::max(0.5f, dashPx / sw), std::max(0.5f, gapPx / sw) };
        D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND, 4.0f, D2D1_DASH_STYLE_CUSTOM, -offsetPx / sw);
        ComPtr<ID2D1StrokeStyle> style;
        m_d2dFactory->CreateStrokeStyle(props, dashes, 2, &style);
        return style;
    };

    switch (p.style) {
    case BeatGlowStyle::AmbientPulse: {
        m_solidBrush->SetColor(primaryCol);
        strokeLayeredBloom(path.Get(), m_solidBrush.Get(), dynThickness, masterAlpha, m_roundJoinStyle.Get());
        break;
    }

    case BeatGlowStyle::NeonRunner: {
        // Subtle ambient base around the full perimeter + notch
        m_solidBrush->SetColor(primaryCol);
        m_solidBrush->SetOpacity(masterAlpha * 0.16f);
        m_d2dContext->DrawGeometry(path.Get(), m_solidBrush.Get(), dynThickness * 1.1f, m_roundJoinStyle.Get());

        // Racing rotational neon strip whose length expands on bass hits
        const float stripLen = perimeter * std::clamp(0.16f + 0.18f * m_beatSmooth + 0.08f * m_energySmooth, 0.12f, 0.48f);
        const float gapLen   = std::max(20.0f, perimeter - stripLen);
        const float offsetPx = m_travelPhase * perimeter;

        const float widths[4] = { dynThickness * 3.6f, dynThickness * 2.0f, dynThickness * 1.15f, std::max(1.8f, dynThickness * 0.50f) };
        const float alphas[4] = { 0.14f, 0.28f, 0.62f, 0.98f };

        for (int i = 0; i < 4; ++i) {
            auto dashStyle = makeCustomDash(stripLen, gapLen, offsetPx, widths[i]);
            if (!dashStyle) continue;
            if (i == 3) {
                // Bright hot core
                m_solidBrush->SetColor(D2D1::ColorF(
                    std::min(1.0f, primaryCol.r + 0.35f),
                    std::min(1.0f, primaryCol.g + 0.35f),
                    std::min(1.0f, primaryCol.b + 0.35f), 1.0f));
            } else {
                m_solidBrush->SetColor(primaryCol);
            }
            m_solidBrush->SetOpacity(std::clamp(masterAlpha * alphas[i], 0.0f, 1.0f));
            m_d2dContext->DrawGeometry(path.Get(), m_solidBrush.Get(), widths[i], dashStyle.Get());
        }
        break;
    }

    case BeatGlowStyle::LiquidFlow: {
        // Rotating multi-stop liquid neon gradient flowing around edges and notch
        const float cx = w * 0.5f, cy = h * 0.5f;
        const float rx = w * 0.62f, ry = h * 0.62f;
        D2D1_POINT_2F p0 = { cx + std::cos(m_flowAngle) * rx, cy + std::sin(m_flowAngle) * ry };
        D2D1_POINT_2F p1 = { cx - std::cos(m_flowAngle) * rx, cy - std::sin(m_flowAngle) * ry };

        D2D1_COLOR_F midCol = D2D1::ColorF(
            (primaryCol.r + secondaryCol.r) * 0.5f + 0.12f * m_beatSmooth,
            (primaryCol.g + secondaryCol.g) * 0.5f + 0.12f * m_beatSmooth,
            (primaryCol.b + secondaryCol.b) * 0.5f + 0.12f * m_beatSmooth, 1.0f);

        D2D1_GRADIENT_STOP stops[4] = {
            { 0.00f, primaryCol },
            { 0.35f, secondaryCol },
            { 0.70f, midCol },
            { 1.00f, primaryCol }
        };

        ComPtr<ID2D1GradientStopCollection> stopCol;
        ComPtr<ID2D1LinearGradientBrush> flowBrush;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 4, &stopCol)) &&
            SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(p0, p1), stopCol.Get(), &flowBrush))) {
            strokeLayeredBloom(path.Get(), flowBrush.Get(), dynThickness * 1.1f, masterAlpha, m_roundJoinStyle.Get());

            // Secondary flowing liquid highlight ribbon
            float waveLen = perimeter * 0.32f;
            float waveGap = std::max(20.0f, perimeter * 0.18f);
            float wCore = dynThickness * 0.75f;
            if (auto waveStyle = makeCustomDash(waveLen, waveGap, m_travelPhase * perimeter, wCore)) {
                flowBrush->SetOpacity(std::clamp(masterAlpha * (0.45f + 0.50f * m_beatSmooth), 0.0f, 1.0f));
                m_d2dContext->DrawGeometry(path.Get(), flowBrush.Get(), wCore, waveStyle.Get());
            }
        }
        break;
    }

    case BeatGlowStyle::DualComet: {
        const float stripLen = perimeter * std::clamp(0.14f + 0.14f * m_beatSmooth, 0.10f, 0.32f);
        const float gapLen   = std::max(20.0f, perimeter - stripLen);
        const float offA     = m_travelPhase * perimeter;
        const float offB     = std::fmod(m_travelPhase + 0.5f, 1.0f) * perimeter;

        auto drawComet = [&](float offsetPx, D2D1_COLOR_F col) {
            const float widths[3] = { dynThickness * 3.2f, dynThickness * 1.6f, std::max(1.8f, dynThickness * 0.55f) };
            const float alphas[3] = { 0.16f, 0.42f, 0.96f };
            for (int i = 0; i < 3; ++i) {
                auto dash = makeCustomDash(stripLen, gapLen, offsetPx, widths[i]);
                if (!dash) continue;
                m_solidBrush->SetColor(col);
                m_solidBrush->SetOpacity(std::clamp(masterAlpha * alphas[i], 0.0f, 1.0f));
                m_d2dContext->DrawGeometry(path.Get(), m_solidBrush.Get(), widths[i], dash.Get());
            }
        };

        drawComet(offA, primaryCol);
        drawComet(offB, secondaryCol);
        break;
    }

    case BeatGlowStyle::PrismWave: {
        const float cx = w * 0.5f, cy = h * 0.5f;
        const float rx = w * 0.65f, ry = h * 0.65f;
        D2D1_POINT_2F p0 = { cx + std::cos(m_flowAngle) * rx, cy + std::sin(m_flowAngle) * ry };
        D2D1_POINT_2F p1 = { cx - std::cos(m_flowAngle) * rx, cy - std::sin(m_flowAngle) * ry };

        float baseHue = p.animTime * 55.0f + m_beatSmooth * 35.0f;
        D2D1_GRADIENT_STOP stops[5] = {
            { 0.00f, hsvToColor(baseHue,          0.90f, 1.0f) },
            { 0.25f, hsvToColor(baseHue + 72.0f,  0.90f, 1.0f) },
            { 0.50f, hsvToColor(baseHue + 144.0f, 0.90f, 1.0f) },
            { 0.75f, hsvToColor(baseHue + 216.0f, 0.90f, 1.0f) },
            { 1.00f, hsvToColor(baseHue + 288.0f, 0.90f, 1.0f) }
        };

        ComPtr<ID2D1GradientStopCollection> stopCol;
        ComPtr<ID2D1LinearGradientBrush> prismBrush;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 5, &stopCol)) &&
            SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(p0, p1), stopCol.Get(), &prismBrush))) {
            strokeLayeredBloom(path.Get(), prismBrush.Get(), dynThickness, masterAlpha, m_roundJoinStyle.Get());
        }
        break;
    }

    default:
        break;
    }

    m_d2dContext->EndDraw();
    m_swapChain->Present(0, 0);
}

void BeatGlowOverlay::shutdown() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_dcompVisual.Reset();
    m_dcompTarget.Reset();
    m_dcompDevice.Reset();
    m_roundJoinStyle.Reset();
    m_solidBrush.Reset();
    m_d2dTarget.Reset();
    m_d2dContext.Reset();
    m_d2dDevice.Reset();
    m_d2dFactory.Reset();
    m_swapChain.Reset();
    m_dxgiDevice.Reset();
    m_d3dDevice.Reset();
    m_visible = false;
}