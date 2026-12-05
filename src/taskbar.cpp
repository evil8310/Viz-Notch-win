#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "taskbar.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
    constexpr int kWcaAccentPolicy = 19;

    constexpr int kAccentDisabled                 = 0;
    constexpr int kAccentEnableTransparentGrad    = 2;
    constexpr int kAccentEnableBlurBehind         = 3;
    constexpr int kAccentEnableAcrylicBlurBehind  = 4;

    DWORD packAABBGGRR(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
        return (static_cast<DWORD>(a) << 24) |
               (static_cast<DWORD>(b) << 16) |
               (static_cast<DWORD>(g) << 8)  |
               static_cast<DWORD>(r);
    }

    uint8_t floatToByte(float v) {
        return static_cast<uint8_t>(std::round(std::clamp(v, 0.0f, 1.0f) * 255.0f));
    }

    BOOL CALLBACK findSecondaryTaskbars(HWND hwnd, LPARAM lParam) {
        wchar_t cls[64] = {};
        if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) > 0) {
            if (wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
                auto* list = reinterpret_cast<std::vector<HWND>*>(lParam);
                list->push_back(hwnd);
            }
        }
        return TRUE;
    }
}

bool TaskbarStyler::initialize() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return false;

    m_setWca = reinterpret_cast<SetWindowCompositionAttributeFn>(
        GetProcAddress(user32, "SetWindowCompositionAttribute"));
    return m_setWca != nullptr;
}

void TaskbarStyler::applyPolicyToAllTaskbars(const AccentPolicy& policy) {
    if (!m_setWca) return;

    std::vector<HWND> taskbars;
    if (HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr)) {
        taskbars.push_back(primary);
    }
    EnumWindows(findSecondaryTaskbars, reinterpret_cast<LPARAM>(&taskbars));

    AccentPolicy mutablePolicy = policy;
    WindowCompositionAttribData data = {};
    data.attrib = kWcaAccentPolicy;
    data.pvData = &mutablePolicy;
    data.cbData = sizeof(mutablePolicy);

    for (HWND tb : taskbars) {
        m_setWca(tb, &data);
    }
}

void TaskbarStyler::apply(TaskbarMode mode, float accentR, float accentG, float accentB, bool hasMedia) {
    if (!m_setWca) return;

    if (mode == TaskbarMode::Off) {
        restore();
        return;
    }

    AccentPolicy policy = {};
    switch (mode) {
    case TaskbarMode::Clear:
        policy.accentState   = kAccentEnableTransparentGrad;
        policy.accentFlags   = 2;
        policy.gradientColor = packAABBGGRR(0x00, 0x00, 0x00, 0x00);
        break;

    case TaskbarMode::Blur:
        policy.accentState   = kAccentEnableAcrylicBlurBehind;
        policy.accentFlags   = 2;
        policy.gradientColor = packAABBGGRR(0x55, 0x10, 0x12, 0x16);
        break;

    case TaskbarMode::AlbumTint:
        policy.accentState = kAccentEnableAcrylicBlurBehind;
        policy.accentFlags = 2;
        if (hasMedia) {
            // Darken the album accent slightly so white taskbar icons stay legible
            uint8_t r = floatToByte(accentR * 0.55f);
            uint8_t g = floatToByte(accentG * 0.55f);
            uint8_t b = floatToByte(accentB * 0.55f);
            policy.gradientColor = packAABBGGRR(0x88, r, g, b);
        } else {
            policy.gradientColor = packAABBGGRR(0x66, 0x12, 0x14, 0x18);
        }
        break;

    default:
        return;
    }

    applyPolicyToAllTaskbars(policy);
    m_isModified = true;
}

void TaskbarStyler::restore() {
    if (!m_setWca || !m_isModified) return;

    AccentPolicy policy = {};
    policy.accentState   = kAccentDisabled;
    policy.accentFlags   = 0;
    policy.gradientColor = 0;

    applyPolicyToAllTaskbars(policy);
    m_isModified = false;
}