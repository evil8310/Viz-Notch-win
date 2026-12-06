#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <string>

enum class ClockFaceStyle : int {
    MinimalDigital = 0,
    RetroFlip      = 1,
    SwissAnalog    = 2,
    Editorial      = 3,
    NeonGlow       = 4,
    OrbitRing      = 5,
    BinaryMatrix   = 6
};

struct ClockRenderParams {
    ClockFaceStyle style = ClockFaceStyle::MinimalDigital;
    float cx = 960.0f;
    float cy = 220.0f;
    float scale = 1.0f;
    float alpha = 1.0f;
    bool use24Hour = false;
    bool showSeconds = false;
    bool showDate = true;
    D2D1_COLOR_F primary   = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f);
    D2D1_COLOR_F secondary = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f);
    float animTime = 0.0f;
};

class ClockFaceRenderer {
public:
    bool initialize(ID2D1Factory* d2dFactory, ID2D1DeviceContext* ctx, IDWriteFactory* dwrite);
    void draw(const ClockRenderParams& p);
    void shutdown();

    static const wchar_t* styleName(int styleIndex);

private:
    void drawMinimalDigital(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawRetroFlip(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawSwissAnalog(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawEditorial(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawNeonGlow(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawOrbitRing(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawBinaryMatrix(const ClockRenderParams& p, const SYSTEMTIME& st);
    void drawDateSubtitle(float cx, float topY, const SYSTEMTIME& st, float alpha, D2D1_COLOR_F tint);

    ID2D1Factory* m_factory = nullptr;
    ID2D1DeviceContext* m_ctx = nullptr;
    IDWriteFactory* m_dwrite = nullptr;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_roundStroke;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_bigLightFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_bigBoldFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_flipDigitFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_editorialFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_medFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_dateFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_smallFmt;
};