#pragma once

// Build the status bar, navigation rail and all five pages.
void uiBegin();
// Refresh the status bar and the visible page (runs every 500 ms).
void uiRefresh();
// True once after the user asked for the Wi-Fi/printer setup portal.
bool uiPortalRequested();
// Screen dimmed after inactivity (locks the screen if a PIN is set).
void uiScreenIdle();
void uiSplash();   // start-up animation; call right after the display starts

namespace ui {
void requestPortal();
}
