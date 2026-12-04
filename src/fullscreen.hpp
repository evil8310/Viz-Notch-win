#pragma once
#include <windows.h>

bool isFullscreenAppActive(HMONITOR notchMonitor, HWND selfHwnd);
bool isMaximizedOrTopOverlapActive(HMONITOR notchMonitor, HWND selfHwnd);