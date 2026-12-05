#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "chikoo.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    constexpr uint64_t kWindowMs        = 5000; // 5-second rolling WPM window
    constexpr uint64_t kMinSpanMs       = 1500; // Minimum span to avoid 1-key 300+ WPM spikes
    constexpr uint64_t kTypingIdleMs    = 3000; // Consider typing paused after 3s
    constexpr uint64_t kHistoryStepMs   = 500;  // Sparkline bar sample every 0.5s
    constexpr uint64_t kStaleKeyTimeout = 8000; // Safety clear if a key-up was lost (e.g. UAC/Admin focus)

    // Normalize ambiguous virtual keys (Shift/Ctrl/Alt) using scan code and E0 flag
    USHORT resolveVirtualKey(const RAWKEYBOARD& kb) {
        USHORT vk = kb.VKey;
        const bool isE0 = (kb.Flags & RI_KEY_E0) != 0;

        if (vk == VK_SHIFT) {
            UINT mapped = MapVirtualKeyW(kb.MakeCode, MAPVK_VSC_TO_VK_EX);
            if (mapped != 0) return static_cast<USHORT>(mapped);
        } else if (vk == VK_CONTROL) {
            return isE0 ? VK_RCONTROL : VK_LCONTROL;
        } else if (vk == VK_MENU) {
            return isE0 ? VK_RMENU : VK_LMENU;
        }
        return vk;
    }

    // Pure modifiers & navigation keys bounce the keycap but shouldn't inflate WPM
    bool countsTowardWpm(USHORT vk) {
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return true;
        if (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) return true;

        switch (vk) {
        case VK_SPACE:
        case VK_BACK:
        case VK_RETURN:
        case VK_TAB:
        case VK_OEM_1:
        case VK_OEM_PLUS:
        case VK_OEM_COMMA:
        case VK_OEM_MINUS:
        case VK_OEM_PERIOD:
        case VK_OEM_2:
        case VK_OEM_3:
        case VK_OEM_4:
        case VK_OEM_5:
        case VK_OEM_6:
        case VK_OEM_7:
        case VK_OEM_102:
            return true;
        default:
            return false;
        }
    }

    std::wstring vkeyToLegend(USHORT vk) {
        if (vk >= 'A' && vk <= 'Z') {
            return std::wstring(1, static_cast<wchar_t>(vk));
        }
        if (vk >= '0' && vk <= '9') {
            return std::wstring(1, static_cast<wchar_t>(vk));
        }
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
            return std::wstring(1, static_cast<wchar_t>(L'0' + (vk - VK_NUMPAD0)));
        }
        if (vk >= VK_F1 && vk <= VK_F12) {
            wchar_t buf[8] = {};
            std::swprintf(buf, ARRAYSIZE(buf), L"F%u", static_cast<unsigned>(vk - VK_F1 + 1));
            return buf;
        }

        switch (vk) {
        case VK_SPACE:      return L"SPC";
        case VK_RETURN:     return L"ENT";
        case VK_BACK:       return L"BS";
        case VK_TAB:        return L"TAB";
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:     return L"SHF";
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:   return L"CTL";
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:      return L"ALT";
        case VK_LWIN:
        case VK_RWIN:       return L"WIN";
        case VK_ESCAPE:     return L"ESC";
        case VK_CAPITAL:    return L"CAP";
        case VK_INSERT:     return L"INS";
        case VK_DELETE:     return L"DEL";
        case VK_HOME:       return L"HOM";
        case VK_END:        return L"END";
        case VK_PRIOR:      return L"PGU";
        case VK_NEXT:       return L"PGD";
        case VK_SNAPSHOT:   return L"PRT";
        case VK_PAUSE:      return L"PAU";
        case VK_LEFT:       return L"\x2190";
        case VK_RIGHT:      return L"\x2192";
        case VK_UP:         return L"\x2191";
        case VK_DOWN:       return L"\x2193";
        case VK_MULTIPLY:   return L"*";
        case VK_ADD:        return L"+";
        case VK_SUBTRACT:   return L"-";
        case VK_DECIMAL:    return L".";
        case VK_DIVIDE:     return L"/";
        case VK_OEM_PERIOD: return L".";
        case VK_OEM_COMMA:  return L",";
        case VK_OEM_MINUS:  return L"-";
        case VK_OEM_PLUS:   return L"=";
        case VK_OEM_1:      return L";";
        case VK_OEM_2:      return L"/";
        case VK_OEM_3:      return L"`";
        case VK_OEM_4:      return L"[";
        case VK_OEM_5:      return L"\\";
        case VK_OEM_6:      return L"]";
        case VK_OEM_7:      return L"'";
        default:            return L"KEY";
        }
    }
}

ChikooMonitor::~ChikooMonitor() {
    shutdown();
}

bool ChikooMonitor::initialize(HWND hwnd) {
    if (!hwnd) return false;
    shutdown();

    RAWINPUTDEVICE rid = {};
    rid.usUsagePage = 0x01; // Generic Desktop Controls
    rid.usUsage     = 0x06; // Keyboard
    rid.dwFlags     = RIDEV_INPUTSINK;
    rid.hwndTarget  = hwnd;

    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        return false;
    }

    m_hwnd = hwnd;
    m_registered = true;
    m_lastHistorySampleMs = GetTickCount64();
    return true;
}

void ChikooMonitor::shutdown() {
    if (!m_registered) return;

    RAWINPUTDEVICE rid = {};
    rid.usUsagePage = 0x01;
    rid.usUsage     = 0x06;
    rid.dwFlags     = RIDEV_REMOVE;
    rid.hwndTarget  = nullptr;

    RegisterRawInputDevices(&rid, 1, sizeof(rid));
    m_registered = false;
    m_hwnd = nullptr;
}

bool ChikooMonitor::handleRawInput(LPARAM lParam) {
    alignas(RAWINPUT) BYTE buffer[sizeof(RAWINPUT)] = {};
    UINT size = sizeof(buffer);

    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT,
                        buffer, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) {
        return false;
    }

    const auto* raw = reinterpret_cast<const RAWINPUT*>(buffer);
    if (raw->header.dwType != RIM_TYPEKEYBOARD) return false;

    const RAWKEYBOARD& kb = raw->data.keyboard;

    // Discard synthetic escape-sequence placeholder events (VKey 0 or 0xFF)
    if (kb.VKey == 0 || kb.VKey == 0xFF) return false;

    const USHORT vk = resolveVirtualKey(kb);
    if (vk == 0 || vk >= 256) return false;

    const bool isKeyUp = (kb.Flags & RI_KEY_BREAK) != 0;
    if (isKeyUp) {
        m_keyHeld[vk] = false;
        m_keyHeldSinceMs[vk] = 0;
        return false;
    }

    const uint64_t nowMs = GetTickCount64();

    // Ignore OS key auto-repeat while key is physically held down
    if (m_keyHeld[vk]) {
        if (nowMs - m_keyHeldSinceMs[vk] < kStaleKeyTimeout) {
            return false;
        }
    }

    m_keyHeld[vk] = true;
    m_keyHeldSinceMs[vk] = nowMs;

    m_lastStrokeMs = nowMs;
    m_snapshot.totalKeys++;
    m_snapshot.lastKey = vkeyToLegend(vk);

    if (countsTowardWpm(vk)) {
        m_wpmStrokeTimes.push_back(nowMs);
    }

    recomputeMetrics(nowMs);
    return true;
}

bool ChikooMonitor::tick() {
    const uint64_t nowMs = GetTickCount64();
    const float prevWpm = m_snapshot.wpm;
    const bool prevTyping = m_snapshot.isTyping;

    clearStaleHeldKeys(nowMs);
    recomputeMetrics(nowMs);

    bool historyShifted = false;
    if (nowMs >= m_lastHistorySampleMs + kHistoryStepMs) {
        m_lastHistorySampleMs = nowMs;
        for (size_t i = 0; i + 1 < m_snapshot.wpmHistory.size(); ++i) {
            m_snapshot.wpmHistory[i] = m_snapshot.wpmHistory[i + 1];
        }
        m_snapshot.wpmHistory.back() = m_snapshot.wpm;
        historyShifted = (m_snapshot.wpm > 0.1f || prevWpm > 0.1f);
    }

    return historyShifted || (prevTyping != m_snapshot.isTyping) ||
           (std::fabs(prevWpm - m_snapshot.wpm) > 0.2f);
}

void ChikooMonitor::resetStats() {
    m_wpmStrokeTimes.clear();
    m_keyHeld.fill(false);
    m_keyHeldSinceMs.fill(0);

    m_snapshot.wpm = 0.0f;
    m_snapshot.kps = 0.0f;
    m_snapshot.peakWpm = 0.0f;
    m_snapshot.totalKeys = 0;
    m_snapshot.isTyping = false;
    m_snapshot.lastKey.clear();
    m_snapshot.wpmHistory.fill(0.0f);

    m_lastStrokeMs = 0;
    m_lastHistorySampleMs = GetTickCount64();
}

void ChikooMonitor::clearStaleHeldKeys(uint64_t nowMs) {
    if (m_lastStrokeMs == 0 || (nowMs - m_lastStrokeMs <= kTypingIdleMs)) {
        return;
    }

    for (size_t vk = 0; vk < m_keyHeld.size(); ++vk) {
        if (m_keyHeld[vk] && (nowMs - m_keyHeldSinceMs[vk] > kTypingIdleMs)) {
            if ((GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) == 0) {
                m_keyHeld[vk] = false;
                m_keyHeldSinceMs[vk] = 0;
            }
        }
    }
}

void ChikooMonitor::recomputeMetrics(uint64_t nowMs) {
    while (!m_wpmStrokeTimes.empty() && (nowMs - m_wpmStrokeTimes.front() > kWindowMs)) {
        m_wpmStrokeTimes.pop_front();
    }

    m_snapshot.isTyping = (m_lastStrokeMs > 0) && (nowMs - m_lastStrokeMs <= kTypingIdleMs);

    if (m_wpmStrokeTimes.empty()) {
        m_snapshot.kps = 0.0f;
        m_snapshot.wpm = 0.0f;
        return;
    }

    const uint64_t elapsedMs = nowMs - m_wpmStrokeTimes.front() + 250;
    const uint64_t spanMs = std::clamp<uint64_t>(elapsedMs, kMinSpanMs, kWindowMs);
    const float spanSec = static_cast<float>(spanMs) / 1000.0f;

    const float rawKps = static_cast<float>(m_wpmStrokeTimes.size()) / spanSec;
    const float rawWpm = (rawKps / 5.0f) * 60.0f; // Standard 5 characters = 1 word

    // Light smoothing prevents jagged single-frame jumps while staying responsive
    if (m_snapshot.wpm <= 0.1f) {
        m_snapshot.wpm = rawWpm;
        m_snapshot.kps = rawKps;
    } else {
        m_snapshot.wpm = m_snapshot.wpm * 0.35f + rawWpm * 0.65f;
        m_snapshot.kps = m_snapshot.kps * 0.35f + rawKps * 0.65f;
    }

    if (m_wpmStrokeTimes.size() >= 5 && m_snapshot.wpm > m_snapshot.peakWpm) {
        m_snapshot.peakWpm = m_snapshot.wpm;
    }
}