// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_WINDOW_DISPLAY_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_WINDOW_DISPLAY_H_

#include "build/build_config.h"

class BrowserWindowInterface;

// Explicit native presentation, independent of Chromium activation history.
// A background environment launch does not select or activate its window.
#if BUILDFLAG(IS_MAC)
#include "base/functional/callback_helpers.h"
#include "ui/gfx/native_ui_types.h"

// A one-off copy may draw from a hidden native Widget without ordering it.
base::ScopedClosureRunner PandaAcquireSpaceCompositorForCapture(
    gfx::NativeWindow window, gfx::NativeWindow fallback_window);
bool PandaSelectSpaceBrowser(BrowserWindowInterface* browser);
BrowserWindowInterface* PandaGetSelectedSpaceBrowser();
#elif BUILDFLAG(IS_WIN)
class BrowserView;
bool PandaSelectSpaceBrowser(BrowserWindowInterface* browser);
BrowserWindowInterface* PandaGetSelectedSpaceBrowser();
void PandaPresentSpaceBrowserInactive(BrowserView* view);
bool PandaCanActivateSpaceBrowser(BrowserWindowInterface* browser);
bool PandaSpaceActivationRequested();
#else
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "ui/base/base_window.h"

// Preserve native non-macOS selection without introducing a history stack.
inline bool PandaSelectSpaceBrowser(BrowserWindowInterface* browser) {
  if (!browser || !browser->GetWindow())
    return false;
  browser->GetWindow()->Activate();
  return true;
}
inline BrowserWindowInterface* PandaGetSelectedSpaceBrowser() {
  BrowserWindowInterface* selected = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetWindow() && browser->GetWindow()->IsVisible() &&
            browser->GetWindow()->IsActive()) {
          selected = browser;
          return false;
        }
        return true;
      },
      BrowserCollection::Order::kCreation);
  return selected;
}
#endif

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_WINDOW_DISPLAY_H_
