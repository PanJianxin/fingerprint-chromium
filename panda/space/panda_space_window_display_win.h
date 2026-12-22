// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_WINDOW_DISPLAY_WIN_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_WINDOW_DISPLAY_WIN_H_

// Included by browser_view.cc only. Windows has no AppKit window tab group;
// retain genuine native Browser Widgets, presenting one environment at a time.
#include "base/no_destructor.h"
#include "base/auto_reset.h"
#include "base/scoped_observation.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/panda_space_window_display.h"
#include "content/public/browser/panda_space_config.h"

namespace panda_space_windows {
class Display : public BrowserCollectionObserver {
 public:
  Display() { observation_.Observe(GlobalBrowserCollection::GetInstance()); }
  BrowserWindowInterface* selected() const { return selected_; }
  bool selecting() const { return selecting_; }
  void PresentInactive(BrowserView* view) {
    if (!selected_) {
      view->GetWidget()->ShowInactive();
      selected_ = view->browser();
      return;
    }
    // Popups in the selected environment may be observed without taking the
    // user's foreground focus; popups in background environments stay hidden.
    if (view->browser()->GetProfile() == selected_->GetProfile())
      view->GetWidget()->ShowInactive();
  }
  bool Select(BrowserWindowInterface* browser) {
    auto* view = BrowserView::GetBrowserViewForBrowser(browser);
    if (!view || view->GetWidget()->IsClosed()) return false;
    base::AutoReset<bool> selecting(&selecting_, true);
    auto* widget = view->GetWidget();
    auto* old = selected_ ? BrowserView::GetBrowserViewForBrowser(selected_) : nullptr;
    if (old && old != view && !old->GetWidget()->IsClosed()) {
      const bool maximized = old->GetWidget()->IsMaximized();
      widget->SetBounds(old->GetWidget()->GetRestoredBounds());
      if (maximized) widget->Maximize();
      else if (widget->IsMaximized() || widget->IsMinimized()) widget->Restore();
    }
    selected_ = browser;
    // Only this explicit user/API selection activates a native window. Regular
    // Browser::Show/Activate calls (including CDP-created targets) cannot do so.
    widget->ShowInactive();
    widget->Activate();
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* other) {
          if (other->GetProfile() != browser->GetProfile() && other->GetWindow())
            other->GetWindow()->Hide();
          return true;
        });
    return true;
  }
  void OnBrowserClosed(BrowserWindowInterface* browser) override {
    if (selected_ != browser) return;
    selected_ = nullptr;
    // Never retain a closing Browser pointer. Re-evaluate live windows only
    // after the collection has finished removing the closing one.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] {
          auto& display = Get();
          if (display.selected_) return;
          GlobalBrowserCollection::GetInstance()->ForEach(
              [&](BrowserWindowInterface* candidate) {
                auto* view = BrowserView::GetBrowserViewForBrowser(candidate);
                if (view && !view->GetWidget()->IsClosed() &&
                    candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
                  display.PresentInactive(view);
                  return false;
                }
                return true;
              }, BrowserCollection::Order::kCreation);
        }));
  }
  static Display& Get() { static base::NoDestructor<Display> value; return *value; }
 private:
  bool selecting_ = false;
  raw_ptr<BrowserWindowInterface> selected_ = nullptr;
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      observation_{this};
};
}  // namespace panda_space_windows

bool PandaSelectSpaceBrowser(BrowserWindowInterface* browser) {
  return panda_space_windows::Display::Get().Select(browser);
}
BrowserWindowInterface* PandaGetSelectedSpaceBrowser() {
  return panda_space_windows::Display::Get().selected();
}
bool PandaCanActivateSpaceBrowser(BrowserWindowInterface* browser) {
  auto* selected = panda_space_windows::Display::Get().selected();
  return selected && browser && selected->GetProfile() == browser->GetProfile();
}
bool PandaSpaceActivationRequested() {
  return panda_space_windows::Display::Get().selecting();
}
void PandaPresentSpaceBrowserInactive(BrowserView* view) {
  panda_space_windows::Display::Get().PresentInactive(view);
}
#endif
