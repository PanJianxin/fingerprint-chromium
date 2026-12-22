// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_UI_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_UI_H_

#include <string>
#include "base/functional/callback.h"
#include "base/values.h"
#include "third_party/skia/include/core/SkColor.h"

inline constexpr SkColor PANDA_SPACE_HEADER_COLOR = SkColorSetRGB(246, 247, 249);

class BrowserWindowInterface;
namespace gfx {
class Point;
}

// Metadata-only UI/lifecycle bridge. Page rendering and native input never
// travel through this interface or the local manager's control socket.
using PandaSpaceActionHandler =
    base::RepeatingCallback<void(std::string, base::DictValue)>;
void PandaSetSpaceActionHandler(PandaSpaceActionHandler handler);
// Idempotently show the overview; only its return action or Esc dismisses it.
void PandaShowSpaceOverview(BrowserWindowInterface* browser);
bool PandaSpaceOverviewIsVisible(const BrowserWindowInterface* browser);
int PandaSpaceOverviewNonClientHitTest(BrowserWindowInterface* browser,
                                       const gfx::Point& point);
void PandaRefreshSpaceIdentity(BrowserWindowInterface* browser);
void PandaSetSpaceAgentState(BrowserWindowInterface* browser,
                             bool active,
                             const std::string& action,
                             int x,
                             int y);

#endif
