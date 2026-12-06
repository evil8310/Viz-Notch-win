#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "clock_faces.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr float kPi = 3.1415926535f;

    int displayHour(WORD hour24, bool use24Hour) {
        if (use24Hour) return static_cast<int>(hour24);
        int h = static_cast<int>(hour24 % 12);
        return (h == 0) ? 12 : h;
    }

    std::wstring formatDateString(const SYSTEMTIME& st) {
        static const wchar_t* kDays[7] = {
            L"Sunday", L"Monday", L"Tuesday", L"Wednesday",
            L"Thursday", L"Friday", L"Saturday"
        };
        static const wchar_t* kMonths[12] = {
            L"January", L"February", L"March", L"April", L"May", L"June",
            L"July", L"August", L"September", L"October", L"November", L"December"
        };
        int d = std::clamp<int>(st.wDayOfWeek, 0, 6);
        int m = std::clamp<int>(st.wMonth - 1, 0, 11);
        wchar_t buf[64] = {};
        std::swprintf(buf, ARRAYSIZE(buf), L"%s, %s %u", kDays[d], kMonths[m], st.wDay);
        return buf;
    }

    void centerFormat(IDWriteTextFormat* fmt) {
        if (!fmt) return;
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
}

const wchar_t* ClockFaceRenderer::styleName(int styleIndex) {
    switch (styleIndex) {
    case 1: return L"Retro Flip";
    case 2: return L"Swiss Analog";
    case 3: return L"Editorial";
    case 4: return L"Neon Glow";
    case 5: return L"Orbit Ring";
    case 6: return L"Binary Matrix";
    default: return L"Minimal Digital";
    }
}

bool ClockFaceRenderer::initialize(ID2D1Factory* d2dFactory, ID2D1DeviceContext* ctx, IDWriteFactory* dwrite) {
    m_factory = d2dFactory;
    m_ctx = ctx;
    m_dwrite = dwrite;
    if (!m_factory || !m_ctx || !m_dwrite) return false;

    m_ctx->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &m_brush);

    D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND);
    m_factory->CreateStrokeStyle(sp, nullptr, 0, &m_roundStroke);

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        96.0f, L"en-US", &m_bigLightFmt);
    centerFormat(m_bigLightFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        92.0f, L"en-US", &m_bigBoldFmt);
    centerFormat(m_bigBoldFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        74.0f, L"en-US", &m_flipDigitFmt);
    centerFormat(m_flipDigitFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        104.0f, L"en-US", &m_editorialFmt);
    centerFormat(m_editorialFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        42.0f, L"en-US", &m_medFmt);
    centerFormat(m_medFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        16.0f, L"en-US", &m_dateFmt);
    centerFormat(m_dateFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        12.5f, L"en-US", &m_smallFmt);
    centerFormat(m_smallFmt.Get());

    return true;
}

void ClockFaceRenderer::drawDateSubtitle(float cx, float topY, const SYSTEMTIME& st,
                                         float alpha, D2D1_COLOR_F tint) {
    if (!m_dateFmt) return;
    std::wstring dateStr = formatDateString(st);
    m_brush->SetColor(D2D1::ColorF(
        0.72f + tint.r * 0.20f,
        0.74f + tint.g * 0.20f,
        0.80f + tint.b * 0.18f, 1.0f));
    m_brush->SetOpacity(0.84f * alpha);
    D2D1_RECT_F r = D2D1::RectF(cx - 220.0f, topY, cx + 220.0f, topY + 26.0f);
    m_ctx->DrawTextW(dateStr.c_str(), static_cast<UINT32>(dateStr.size()),
        m_dateFmt.Get(), r, m_brush.Get());
}

void ClockFaceRenderer::drawMinimalDigital(const ClockRenderParams& p, const SYSTEMTIME& st) {
    int h = displayHour(st.wHour, p.use24Hour);
    wchar_t timeBuf[32] = {};
    if (p.showSeconds) {
        std::swprintf(timeBuf, ARRAYSIZE(timeBuf), L"%02d:%02d:%02d", h, st.wMinute, st.wSecond);
    } else {
        std::swprintf(timeBuf, ARRAYSIZE(timeBuf), L"%02d:%02d", h, st.wMinute);
    }

    // Soft drop shadow for wallpaper legibility
    D2D1_RECT_F shR = D2D1::RectF(-280.0f, -64.0f + 4.0f, 280.0f, 52.0f + 4.0f);
    m_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
    m_brush->SetOpacity(0.42f * p.alpha);
    m_ctx->DrawTextW(timeBuf, static_cast<UINT32>(std::wcslen(timeBuf)),
        m_bigLightFmt.Get(), shR, m_brush.Get());

    D2D1_RECT_F tR = D2D1::RectF(-280.0f, -64.0f, 280.0f, 52.0f);
    m_brush->SetColor(D2D1::ColorF(0.97f, 0.98f, 1.00f, 1.0f));
    m_brush->SetOpacity(p.alpha);
    m_ctx->DrawTextW(timeBuf, static_cast<UINT32>(std::wcslen(timeBuf)),
        m_bigLightFmt.Get(), tR, m_brush.Get());

    if (!p.use24Hour && m_smallFmt) {
        const wchar_t* ampm = (st.wHour >= 12) ? L"PM" : L"AM";
        float xOff = p.showSeconds ? 215.0f : 148.0f;
        m_brush->SetColor(p.primary);
        m_brush->SetOpacity(0.90f * p.alpha);
        D2D1_RECT_F apR = D2D1::RectF(xOff - 24.0f, 14.0f, xOff + 24.0f, 36.0f);
        m_ctx->DrawTextW(ampm, 2, m_smallFmt.Get(), apR, m_brush.Get());
    }

    if (p.showDate) {
        drawDateSubtitle(0.0f, 52.0f, st, p.alpha, p.secondary);
    }
}

void ClockFaceRenderer::drawRetroFlip(const ClockRenderParams& p, const SYSTEMTIME& st) {
    int h = displayHour(st.wHour, p.use24Hour);
    wchar_t hBuf[8] = {}, mBuf[8] = {}, sBuf[8] = {};
    std::swprintf(hBuf, ARRAYSIZE(hBuf), L"%02d", h);
    std::swprintf(mBuf, ARRAYSIZE(mBuf), L"%02d", st.wMinute);
    std::swprintf(sBuf, ARRAYSIZE(sBuf), L"%02d", st.wSecond);

    auto drawTile = [&](float cx, const wchar_t* txt, const wchar_t* cornerTag) {
        const float w = 114.0f;
        const float hTile = 118.0f;
        D2D1_RECT_F rc = D2D1::RectF(cx - w * 0.5f, -hTile * 0.5f, cx + w * 0.5f, hTile * 0.5f);

        // Soft shadow
        D2D1_RECT_F sh = D2D1::RectF(rc.left + 2.0f, rc.top + 6.0f, rc.right + 2.0f, rc.bottom + 8.0f);
        m_brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
        m_brush->SetOpacity(0.48f * p.alpha);
        m_ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 14.0f, 14.0f), m_brush.Get());

        // Obsidian flap body
        m_brush->SetColor(D2D1::ColorF(0.075f, 0.080f, 0.105f, 1.0f));
        m_brush->SetOpacity(0.92f * p.alpha);
        m_ctx->FillRoundedRectangle(D2D1::RoundedRect(rc, 14.0f, 14.0f), m_brush.Get());

        // Subtle upper-half highlight
        D2D1_RECT_F topHalf = D2D1::RectF(rc.left + 1.0f, rc.top + 1.0f, rc.right - 1.0f, 0.0f);
        m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_brush->SetOpacity(0.045f * p.alpha);
        m_ctx->FillRoundedRectangle(D2D1::RoundedRect(topHalf, 13.0f, 13.0f), m_brush.Get());

        // Rim border
        m_brush->SetColor(p.primary);
        m_brush->SetOpacity(0.24f * p.alpha);
        m_ctx->DrawRoundedRectangle(D2D1::RoundedRect(rc, 14.0f, 14.0f), m_brush.Get(), 1.1f);

        // Bold digits
        m_brush->SetColor(D2D1::ColorF(0.95f, 0.96f, 0.99f, 1.0f));
        m_brush->SetOpacity(p.alpha);
        m_ctx->DrawTextW(txt, static_cast<UINT32>(std::wcslen(txt)), m_flipDigitFmt.Get(), rc, m_brush.Get());

        // Split-flap center seam + side hinge pins
        m_brush->SetColor(D2D1::ColorF(0.015f, 0.018f, 0.024f, 1.0f));
        m_brush->SetOpacity(0.90f * p.alpha);
        m_ctx->DrawLine({ rc.left + 2.0f, 0.0f }, { rc.right - 2.0f, 0.0f }, m_brush.Get(), 2.6f);

        m_brush->SetColor(D2D1::ColorF(0.45f, 0.48f, 0.56f, 1.0f));
        m_brush->SetOpacity(0.55f * p.alpha);
        m_ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 3.0f, -6.0f, rc.left + 7.0f, 6.0f), 1.5f, 1.5f), m_brush.Get());
        m_ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.right - 7.0f, -6.0f, rc.right - 3.0f, 6.0f), 1.5f, 1.5f), m_brush.Get());

        if (cornerTag && m_smallFmt) {
            m_brush->SetColor(p.primary);
            m_brush->SetOpacity(0.88f * p.alpha);
            D2D1_RECT_F tagR = D2D1::RectF(rc.left + 8.0f, rc.bottom - 24.0f, rc.left + 40.0f, rc.bottom - 6.0f);
            m_ctx->DrawTextW(cornerTag, static_cast<UINT32>(std::wcslen(cornerTag)), m_smallFmt.Get(), tagR, m_brush.Get());
        }
    };

    const wchar_t* ampm = p.use24Hour ? nullptr : ((st.wHour >= 12) ? L"PM" : L"AM");
    if (p.showSeconds) {
        drawTile(-132.0f, hBuf, ampm);
        drawTile(0.0f,    mBuf, nullptr);
        drawTile(132.0f,  sBuf, nullptr);
    } else {
        drawTile(-66.0f, hBuf, ampm);
        drawTile( 66.0f, mBuf, nullptr);
    }

    if (p.showDate) {
        drawDateSubtitle(0.0f, 70.0f, st, p.alpha, p.secondary);
    }
}

void ClockFaceRenderer::drawSwissAnalog(const ClockRenderParams& p, const SYSTEMTIME& st) {
    const float r = 92.0f;

    // Frosted dial backdrop
    m_brush->SetColor(D2D1::ColorF(0.045f, 0.050f, 0.072f, 1.0f));
    m_brush->SetOpacity(0.76f * p.alpha);
    m_ctx->FillEllipse(D2D1::Ellipse({ 0.0f, 0.0f }, r, r), m_brush.Get());

    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_brush->SetOpacity(0.18f * p.alpha);
    m_ctx->DrawEllipse(D2D1::Ellipse({ 0.0f, 0.0f }, r, r), m_brush.Get(), 1.6f);

    // 60 minute ticks + 12 bold hour markers
    for (int i = 0; i < 60; ++i) {
        float ang = (static_cast<float>(i) / 60.0f) * 2.0f * kPi - kPi * 0.5f;
        bool isHour = (i % 5 == 0);
        bool isQuarter = (i % 15 == 0);
        float rOuter = r - 7.0f;
        float rInner = isQuarter ? (r - 22.0f) : (isHour ? (r - 17.0f) : (r - 11.5f));

        m_brush->SetColor(D2D1::ColorF(0.95f, 0.96f, 0.99f, 1.0f));
        m_brush->SetOpacity((isHour ? 0.90f : 0.34f) * p.alpha);
        m_ctx->DrawLine(
            { std::cos(ang) * rInner, std::sin(ang) * rInner },
            { std::cos(ang) * rOuter, std::sin(ang) * rOuter },
            m_brush.Get(), isQuarter ? 3.2f : (isHour ? 2.2f : 1.0f), m_roundStroke.Get());
    }

    float secExact = static_cast<float>(st.wSecond) + static_cast<float>(st.wMilliseconds) * 0.001f;
    float minExact = static_cast<float>(st.wMinute) + secExact / 60.0f;
    float hrExact  = static_cast<float>(st.wHour % 12) + minExact / 60.0f;

    float hrAng  = (hrExact  / 12.0f) * 2.0f * kPi - kPi * 0.5f;
    float minAng = (minExact / 60.0f) * 2.0f * kPi - kPi * 0.5f;
    float secAng = (secExact / 60.0f) * 2.0f * kPi - kPi * 0.5f;

    // Hour hand
    m_brush->SetColor(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f));
    m_brush->SetOpacity(p.alpha);
    m_ctx->DrawLine(
        { -std::cos(hrAng) * 14.0f, -std::sin(hrAng) * 14.0f },
        {  std::cos(hrAng) * (r * 0.52f), std::sin(hrAng) * (r * 0.52f) },
        m_brush.Get(), 5.0f, m_roundStroke.Get());

    // Minute hand
    m_ctx->DrawLine(
        { -std::cos(minAng) * 16.0f, -std::sin(minAng) * 16.0f },
        {  std::cos(minAng) * (r * 0.76f), std::sin(minAng) * (r * 0.76f) },
        m_brush.Get(), 3.4f, m_roundStroke.Get());

    // Swiss railway sweeping second hand with lollipop tip
    if (p.showSeconds) {
        m_brush->SetColor(p.primary);
        m_brush->SetOpacity(0.96f * p.alpha);
        float tipR = r * 0.74f;
        m_ctx->DrawLine(
            { -std::cos(secAng) * 20.0f, -std::sin(secAng) * 20.0f },
            {  std::cos(secAng) * tipR,   std::sin(secAng) * tipR },
            m_brush.Get(), 1.6f, m_roundStroke.Get());
        m_ctx->FillEllipse(D2D1::Ellipse({ std::cos(secAng) * tipR, std::sin(secAng) * tipR }, 4.5f, 4.5f), m_brush.Get());
    }

    // Center cap
    m_brush->SetColor(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f));
    m_brush->SetOpacity(p.alpha);
    m_ctx->FillEllipse(D2D1::Ellipse({ 0.0f, 0.0f }, 5.0f, 5.0f), m_brush.Get());
    m_brush->SetColor(p.primary);
    m_ctx->FillEllipse(D2D1::Ellipse({ 0.0f, 0.0f }, 2.4f, 2.4f), m_brush.Get());

    if (p.showDate) {
        drawDateSubtitle(0.0f, r + 14.0f, st, p.alpha, p.secondary);
    }
}

void ClockFaceRenderer::drawEditorial(const ClockRenderParams& p, const SYSTEMTIME& st) {
    int h = displayHour(st.wHour, p.use24Hour);
    wchar_t hBuf[8] = {}, mBuf[8] = {};
    std::swprintf(hBuf, ARRAYSIZE(hBuf), L"%02d", h);
    std::swprintf(mBuf, ARRAYSIZE(mBuf), L"%02d", st.wMinute);

    // Subtle accent divider bar
    m_brush->SetColor(p.primary);
    m_brush->SetOpacity(0.85f * p.alpha);
    m_ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(-82.0f, -86.0f, -77.0f, 86.0f), 2.5f, 2.5f), m_brush.Get());

    // Stacked oversized hours (white) over minutes (theme-tinted)
    m_brush->SetColor(D2D1::ColorF(0.97f, 0.98f, 1.00f, 1.0f));
    m_brush->SetOpacity(p.alpha);
    m_ctx->DrawTextW(hBuf, 2, m_editorialFmt.Get(), D2D1::RectF(-68.0f, -104.0f, 108.0f, 4.0f), m_brush.Get());

    m_brush->SetColor(p.primary);
    m_brush->SetOpacity(0.94f * p.alpha);
    m_ctx->DrawTextW(mBuf, 2, m_editorialFmt.Get(), D2D1::RectF(-68.0f, -14.0f, 108.0f, 94.0f), m_brush.Get());

    if (p.showSeconds && m_smallFmt) {
        wchar_t sBuf[8] = {};
        std::swprintf(sBuf, ARRAYSIZE(sBuf), L":%02d", st.wSecond);
        m_brush->SetColor(p.secondary);
        m_brush->SetOpacity(0.85f * p.alpha);
        m_ctx->DrawTextW(sBuf, 3, m_smallFmt.Get(), D2D1::RectF(88.0f, 48.0f, 128.0f, 70.0f), m_brush.Get());
    }

    if (p.showDate) {
        drawDateSubtitle(10.0f, 92.0f, st, p.alpha, p.secondary);
    }
}

void ClockFaceRenderer::drawNeonGlow(const ClockRenderParams& p, const SYSTEMTIME& st) {
    int h = displayHour(st.wHour, p.use24Hour);
    wchar_t timeBuf[32] = {};
    if (p.showSeconds) {
        std::swprintf(timeBuf, ARRAYSIZE(timeBuf), L"%02d:%02d:%02d", h, st.wMinute, st.wSecond);
    } else {
        std::swprintf(timeBuf, ARRAYSIZE(timeBuf), L"%02d:%02d", h, st.wMinute);
    }
    UINT32 len = static_cast<UINT32>(std::wcslen(timeBuf));
    D2D1_RECT_F baseR = D2D1::RectF(-290.0f, -64.0f, 290.0f, 52.0f);

    // Multi-pass offset neon bloom halo
    const float offsets[4][2] = { {-3.0f, 0.0f}, {3.0f, 0.0f}, {0.0f, -3.0f}, {0.0f, 3.0f} };
    m_brush->SetColor(p.primary);
    m_brush->SetOpacity(0.24f * p.alpha);
    for (const auto& o : offsets) {
        D2D1_RECT_F gR = D2D1::RectF(baseR.left + o[0], baseR.top + o[1], baseR.right + o[0], baseR.bottom + o[1]);
        m_ctx->DrawTextW(timeBuf, len, m_bigBoldFmt.Get(), gR, m_brush.Get());
    }

    // Inner tighter secondary glow
    m_brush->SetColor(p.secondary);
    m_brush->SetOpacity(0.45f * p.alpha);
    D2D1_RECT_F g2 = D2D1::RectF(baseR.left, baseR.top - 1.5f, baseR.right, baseR.bottom - 1.5f);
    m_ctx->DrawTextW(timeBuf, len, m_bigBoldFmt.Get(), g2, m_brush.Get());

    // Crisp luminous white-tinted core
    m_brush->SetColor(D2D1::ColorF(
        std::min(1.0f, 0.80f + p.secondary.r * 0.25f),
        std::min(1.0f, 0.82f + p.secondary.g * 0.22f),
        std::min(1.0f, 0.88f + p.secondary.b * 0.20f), 1.0f));
    m_brush->SetOpacity(p.alpha);
    m_ctx->DrawTextW(timeBuf, len, m_bigBoldFmt.Get(), baseR, m_brush.Get());

    if (p.showDate) {
        drawDateSubtitle(0.0f, 52.0f, st, p.alpha, p.primary);
    }
}

void ClockFaceRenderer::drawOrbitRing(const ClockRenderParams& p, const SYSTEMTIME& st) {
    const float rSec = 94.0f;
    const float rMin = 80.0f;
    const float rHr  = 66.0f;

    auto drawArc = [&](float rad, float frac, float strokeW, D2D1_COLOR_F col, float op) {
        m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_brush->SetOpacity(0.09f * p.alpha);
        m_ctx->DrawEllipse(D2D1::Ellipse({ 0.0f, 0.0f }, rad, rad), m_brush.Get(), strokeW);

        float clamped = std::clamp(frac, 0.005f, 0.999f);
        float startA = -kPi * 0.5f;
        float endA   = startA + clamped * 2.0f * kPi;

        ComPtr<ID2D1PathGeometry> geo;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_factory->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
            sink->BeginFigure({ std::cos(startA) * rad, std::sin(startA) * rad }, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(
                { std::cos(endA) * rad, std::sin(endA) * rad },
                D2D1::SizeF(rad, rad), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE,
                (clamped > 0.5f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();

            m_brush->SetColor(col);
            m_brush->SetOpacity(op * p.alpha);
            m_ctx->DrawGeometry(geo.Get(), m_brush.Get(), strokeW, m_roundStroke.Get());
        }
    };

    float secFrac = (static_cast<float>(st.wSecond) + static_cast<float>(st.wMilliseconds) * 0.001f) / 60.0f;
    float minFrac = (static_cast<float>(st.wMinute) + secFrac) / 60.0f;
    float hrFrac  = (static_cast<float>(st.wHour % 12) + minFrac) / 12.0f;

    if (p.showSeconds) {
        drawArc(rSec, secFrac, 3.0f, p.secondary, 0.85f);
    }
    drawArc(rMin, minFrac, 4.5f, p.primary, 0.92f);
    drawArc(rHr,  hrFrac,  5.5f, D2D1::ColorF(0.95f, 0.96f, 1.0f, 1.0f), 0.88f);

    int h = displayHour(st.wHour, p.use24Hour);
    wchar_t buf[16] = {};
    std::swprintf(buf, ARRAYSIZE(buf), L"%02d:%02d", h, st.wMinute);
    m_brush->SetColor(D2D1::ColorF(0.97f, 0.98f, 1.0f, 1.0f));
    m_brush->SetOpacity(p.alpha);
    m_ctx->DrawTextW(buf, static_cast<UINT32>(std::wcslen(buf)),
        m_medFmt.Get(), D2D1::RectF(-65.0f, -26.0f, 65.0f, 26.0f), m_brush.Get());

    if (p.showDate) {
        drawDateSubtitle(0.0f, rSec + 14.0f, st, p.alpha, p.secondary);
    }
}

void ClockFaceRenderer::drawBinaryMatrix(const ClockRenderParams& p, const SYSTEMTIME& st) {
    int h = displayHour(st.wHour, p.use24Hour);
    int digits[6] = {
        h / 10, h % 10,
        st.wMinute / 10, st.wMinute % 10,
        st.wSecond / 10, st.wSecond % 10
    };
    const int cols = p.showSeconds ? 6 : 4;
    const float colStep = 34.0f;
    const float rowStep = 26.0f;
    const float groupGap = 14.0f;

    float totalW = (cols - 1) * colStep + ((cols / 2) - 1) * groupGap;
    float startX = -totalW * 0.5f;
    float startY = -1.5f * rowStep;

    for (int c = 0; c < cols; ++c) {
        float x = startX + c * colStep + (c / 2) * groupGap;
        int val = digits[c];
        D2D1_COLOR_F colTint = (c < 2) ? p.primary : ((c < 4) ? p.secondary : D2D1::ColorF(0.92f, 0.95f, 1.0f, 1.0f));

        for (int bit = 0; bit < 4; ++bit) {
            int bitVal = 1 << (3 - bit); // Top row = 8, bottom row = 1
            float y = startY + bit * rowStep;
            bool on = (val & bitVal) != 0;

            if (on) {
                m_brush->SetColor(colTint);
                m_brush->SetOpacity(0.28f * p.alpha);
                m_ctx->FillEllipse(D2D1::Ellipse({ x, y }, 11.5f, 11.5f), m_brush.Get());

                m_brush->SetOpacity(0.96f * p.alpha);
                m_ctx->FillEllipse(D2D1::Ellipse({ x, y }, 6.8f, 6.8f), m_brush.Get());
            } else {
                m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
                m_brush->SetOpacity(0.14f * p.alpha);
                m_ctx->FillEllipse(D2D1::Ellipse({ x, y }, 5.0f, 5.0f), m_brush.Get());
            }
        }
    }

    // Subtle human-readable footer below the binary grid
    wchar_t buf[24] = {};
    if (p.showSeconds) {
        std::swprintf(buf, ARRAYSIZE(buf), L"%02d:%02d:%02d", h, st.wMinute, st.wSecond);
    } else {
        std::swprintf(buf, ARRAYSIZE(buf), L"%02d:%02d", h, st.wMinute);
    }
    m_brush->SetColor(D2D1::ColorF(0.82f, 0.86f, 0.94f, 1.0f));
    m_brush->SetOpacity(0.78f * p.alpha);
    m_ctx->DrawTextW(buf, static_cast<UINT32>(std::wcslen(buf)),
        m_smallFmt.Get(), D2D1::RectF(-100.0f, 62.0f, 100.0f, 82.0f), m_brush.Get());

    if (p.showDate) {
        drawDateSubtitle(0.0f, 84.0f, st, p.alpha, p.secondary);
    }
}

void ClockFaceRenderer::draw(const ClockRenderParams& p) {
    if (!m_ctx || !m_brush || p.alpha < 0.005f) return;

    SYSTEMTIME st = {};
    GetLocalTime(&st);

    const float sc = std::clamp(p.scale, 0.50f, 1.60f);
    D2D1_MATRIX_3X2_F prev;
    m_ctx->GetTransform(&prev);
    m_ctx->SetTransform(
        D2D1::Matrix3x2F::Scale(sc, sc) *
        D2D1::Matrix3x2F::Translation(p.cx, p.cy) * prev);

    switch (p.style) {
    case ClockFaceStyle::RetroFlip:      drawRetroFlip(p, st);      break;
    case ClockFaceStyle::SwissAnalog:    drawSwissAnalog(p, st);    break;
    case ClockFaceStyle::Editorial:      drawEditorial(p, st);      break;
    case ClockFaceStyle::NeonGlow:       drawNeonGlow(p, st);       break;
    case ClockFaceStyle::OrbitRing:      drawOrbitRing(p, st);      break;
    case ClockFaceStyle::BinaryMatrix:   drawBinaryMatrix(p, st);   break;
    default:                             drawMinimalDigital(p, st); break;
    }

    m_ctx->SetTransform(prev);
}

void ClockFaceRenderer::shutdown() {
    m_smallFmt.Reset();
    m_dateFmt.Reset();
    m_medFmt.Reset();
    m_editorialFmt.Reset();
    m_flipDigitFmt.Reset();
    m_bigBoldFmt.Reset();
    m_bigLightFmt.Reset();
    m_roundStroke.Reset();
    m_brush.Reset();
    m_dwrite = nullptr;
    m_ctx = nullptr;
    m_factory = nullptr;
}