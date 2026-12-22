// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_CONTROLS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_CONTROLS_H_

#include <cmath>
#include <string_view>
#include "base/auto_reset.h"
#include "base/command_line.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/views/frame/panda_space_overview.h"
#include "chrome/browser/ui/views/frame/panda_space_ui.h"
#include "components/vector_icons/vector_icons.h"
#include "components/zoom/zoom_controller.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/base/hit_test.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/compositor.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"

namespace panda_space_controls {
inline auto& ActionHandler() {
  static base::NoDestructor<PandaSpaceActionHandler> handler;
  return *handler;
}
inline void Emit(std::string event, base::DictValue params) {
  if (!ActionHandler().is_null())
    ActionHandler().Run(std::move(event), std::move(params));
}
inline bool DiagnosticsEnabled() {
  return base::CommandLine::ForCurrentProcess()->HasSwitch(
      "panda-native-space-diagnostics");
}
inline void EmitUiTrace(std::string_view stage, base::DictValue params) {
  if (!DiagnosticsEnabled())
    return;
  params.Set("control", "spaceOverview");
  params.Set("stage", std::string(stage));
  params.Set("timeTicksMs",
             base::TimeTicks::Now().since_origin().InMillisecondsF());
  Emit("uiTrace", std::move(params));
}

inline auto CreateInstanceAction() {
  if (ActionHandler().is_null())
    return panda_space_overview::CreateInstanceCallback();
  return base::BindRepeating([](std::string template_id) {
    Emit("createInstanceRequested",
         base::DictValue().Set("templateId", template_id));
  });
}

// AX's default action constructs MouseEvents without the synthesized flag.
// Track the synchronous target independently of object lifetime, so this scope
// is safe even when an accessibility callback changes the native view tree.
inline const void*& AxDefaultActionTarget() {
  static thread_local const void* target = nullptr;
  return target;
}

class Control : public views::Button {
 public:
  METADATA_HEADER(Control, views::Button)
 public:
  explicit Control(BrowserView* browser_view)
      : views::Button(), browser_view_(browser_view) {
    SetCallback(base::BindRepeating(&Control::Invoked, base::Unretained(this)));
    const auto& config = content::panda::GetSpaceConfig(
        browser_view->browser()->profile()->GetPath());
    RememberIdentity(config);
    SetID(0x504102);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetTooltipText(base::UTF8ToUTF16(config.template_name + "\n" + config.name +
                                     "\n" + config.exit_ip +
                                     "\n空间总览（⌥S）"));
    GetViewAccessibility().SetName(
        base::UTF8ToUTF16("空间总览，" + config.name + "，" + config.exit_ip));
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, 10), 9));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* dot = AddChildView(std::make_unique<views::View>());
    dot->SetPreferredSize(gfx::Size(7, 7));
    dot->SetBackground(
        views::CreateRoundedRectBackground(SkColorSetRGB(38, 113, 237), 4));
    auto* identity = AddChildView(std::make_unique<views::Label>(
        base::UTF8ToUTF16(config.enabled ? config.name : "空间总览")));
    identity_label_ = identity;
    identity->SetFontList(
        identity->font_list().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
    identity->SetEnabledColor(SkColorSetRGB(42, 50, 64));
    identity->SetElideBehavior(gfx::ELIDE_TAIL);
    layout->SetFlexForView(identity, 1);
    {
      auto* ip = AddChildView(std::make_unique<views::Label>(base::UTF8ToUTF16(
          config.exit_ip.empty() ? "检测出口 IP…" : config.exit_ip)));
      ip_label_ = ip;
      ip->SetVisible(config.enabled);
      ip->SetEnabledColor(SkColorSetRGB(104, 114, 130));
      ip->SetElideBehavior(gfx::ELIDE_TAIL);
      layout->SetFlexForView(ip, 1);
    }
    auto* icon = AddChildView(std::make_unique<views::ImageView>());
    icon->SetImage(ui::ImageModel::FromVectorIcon(
        kSavedTabGroupBarEverythingIcon, SkColorSetRGB(84, 99, 124), 18));
    // Only the native button receives events; labels and icon never form a
    // second hit target or an embedded browser.
    for (const auto& child : children())
      child->SetCanProcessEventsWithinSubtree(false);
    SetPreferredSize(gfx::Size(config.enabled ? 260 : 120, 34));
    SetProperty(
        views::kFlexBehaviorKey,
        views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToMinimum,
                                 views::MaximumFlexSizeRule::kPreferred)
            .WithOrder(1));
    AddAccelerator(ui::Accelerator(ui::VKEY_S, ui::EF_ALT_DOWN));
    UpdateBackground();
  }
  bool RefreshIdentity() {
    const auto& config =
        content::panda::GetSpaceConfig(browser_view_->GetProfile()->GetPath());
    if (identity_enabled_ == config.enabled && identity_name_ == config.name &&
        identity_template_ == config.template_name &&
        identity_ip_ == config.exit_ip)
      return false;
    RememberIdentity(config);
    identity_label_->SetText(
        base::UTF8ToUTF16(config.enabled ? config.name : "空间总览"));
    ip_label_->SetVisible(config.enabled);
    ip_label_->SetText(base::UTF8ToUTF16(
        config.exit_ip.empty() ? "检测出口 IP…" : config.exit_ip));
    SetTooltipText(base::UTF8ToUTF16(config.template_name + "\n" + config.name +
                                     "\n" + config.exit_ip +
                                     "\n空间总览（⌥S）"));
    GetViewAccessibility().SetName(
        base::UTF8ToUTF16("空间总览，" + config.name + "，" + config.exit_ip));
    PreferredSizeChanged();
    return true;
  }
  gfx::Size GetMinimumSize() const override { return gfx::Size(72, 32); }
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    Invoked(accelerator.ToKeyEvent());
    return true;
  }
  bool HandleAccessibleAction(const ui::AXActionData& action_data) override {
    if (!DiagnosticsEnabled() ||
        action_data.action != ax::mojom::Action::kDoDefault)
      return views::Button::HandleAccessibleAction(action_data);
    base::AutoReset<const void*> default_action_scope(&AxDefaultActionTarget(),
                                                      this);
    return views::Button::HandleAccessibleAction(action_data);
  }
  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (DiagnosticsEnabled()) {
      ++press_count_;
      last_press_ = event.time_stamp();
      TraceInput("mousePressed", event);
    }
    return views::Button::OnMousePressed(event);
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (DiagnosticsEnabled()) {
      ++release_count_;
      TraceInput("mouseReleased", event);
    }
    views::Button::OnMouseReleased(event);
  }
  void OnMouseCaptureLost() override {
    if (DiagnosticsEnabled()) {
      auto params = DiagnosticCounts();
      // No ui::Event accompanies this notification. Do not invent native or
      // synthesized provenance for it.
      params.Set("source", "other");
      EmitUiTrace("mouseCaptureLost", std::move(params));
    }
    views::Button::OnMouseCaptureLost();
  }

 private:
  void OnClickCanceled(const ui::Event& event) override {
    if (DiagnosticsEnabled())
      TraceInput("clickCanceled", event);
    views::Button::OnClickCanceled(event);
  }
  void RememberIdentity(const content::panda::SpaceConfig& config) {
    identity_enabled_ = config.enabled;
    identity_name_ = config.name;
    identity_template_ = config.template_name;
    identity_ip_ = config.exit_ip;
  }
  base::DictValue DiagnosticCounts() const {
    const gfx::Rect bounds = GetWidget() ? GetBoundsInScreen() : gfx::Rect();
    return base::DictValue()
        .Set("windowId", browser_view_->browser()->GetSessionID().id())
        .Set("pressCount", press_count_)
        .Set("releaseCount", release_count_)
        .Set("callbackCount", callback_count_)
        .Set("axDefaultAction", AxDefaultActionTarget() == this)
        .Set("screenX", bounds.x())
        .Set("screenY", bounds.y())
        .Set("screenWidth", bounds.width())
        .Set("screenHeight", bounds.height());
  }
  void TraceInput(std::string_view stage, const ui::Event& event) {
    auto params = DiagnosticCounts();
    params.Set("source", event.IsMouseEvent() ? "mouse"
                         : event.IsKeyEvent() ? "keyboard"
                                              : "other");
    params.Set("synthesized", event.IsSynthesized());
    params.Set("hasNativeEvent", event.HasNativeEvent());
    if (event.IsLocatedEvent()) {
      const gfx::Point point = event.AsLocatedEvent()->location();
      params.Set("localX", point.x());
      params.Set("localY", point.y());
      params.Set("hitTest", HitTestPoint(point));
    }
    params.Set("eventTimeTicksMs",
               event.time_stamp().since_origin().InMillisecondsF());
    if (!event.time_stamp().is_null())
      params.Set(
          "deliveryMs",
          (base::TimeTicks::Now() - event.time_stamp()).InMillisecondsF());
    EmitUiTrace(stage, std::move(params));
  }
  void Invoked(const ui::Event& event) {
    const bool diagnostics = DiagnosticsEnabled();
    const bool opening = !PandaSpaceOverviewVisible(browser_view_);
    const auto started =
        diagnostics ? base::TimeTicks::Now() : base::TimeTicks();
    if (diagnostics) {
      ++callback_count_;
      TraceInput("callback", event);
      auto params = DiagnosticCounts();
      params.Set("opening", opening);
      if (event.IsMouseEvent() && !last_press_.is_null())
        params.Set("pressToCallbackMs",
                   (started - last_press_).InMillisecondsF());
      EmitUiTrace(opening ? "openBegin" : "alreadyOpen", std::move(params));
    }
    PandaOpenSpaceOverview(browser_view_, CreateInstanceAction());
    if (!diagnostics || !opening || !PandaSpaceOverviewVisible(browser_view_))
      return;
    auto attached = DiagnosticCounts();
    attached.Set("durationMs",
                 (base::TimeTicks::Now() - started).InMillisecondsF());
    EmitUiTrace("openAttached", std::move(attached));
    if (GetWidget() && GetWidget()->GetCompositor()) {
      GetWidget()
          ->GetCompositor()
          ->RequestSuccessfulPresentationTimeForNextFrame(base::BindOnce(
              [](base::WeakPtr<BrowserView> view, base::TimeTicks started,
                 base::DictValue counts,
                 const viz::FrameTimingDetails& timing) {
                if (!view || !PandaSpaceOverviewVisible(view.get()))
                  return;
                counts.Set("durationMs",
                           (timing.presentation_feedback.timestamp - started)
                               .InMillisecondsF());
                EmitUiTrace("firstPresentation", std::move(counts));
              },
              browser_view_->GetAsWeakPtr(), started, DiagnosticCounts()));
      browser_view_->SchedulePaint();
    }
  }
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateBackground();
  }
  void UpdateBackground() {
    SetBackground(views::CreateRoundedRectBackground(
        GetState() == STATE_HOVERED ? SkColorSetRGB(233, 239, 249)
                                    : SkColorSetRGB(246, 248, 252),
        17));
    SetBorder(
        views::CreateRoundedRectBorder(1, 17, SkColorSetRGB(226, 232, 242)));
  }
  const raw_ptr<BrowserView> browser_view_;
  raw_ptr<views::Label> identity_label_ = nullptr;
  raw_ptr<views::Label> ip_label_ = nullptr;
  bool identity_enabled_ = false;
  std::string identity_name_, identity_template_, identity_ip_;
  int press_count_ = 0, release_count_ = 0, callback_count_ = 0;
  base::TimeTicks last_press_;
};

BEGIN_METADATA(Control)
END_METADATA

inline constexpr int kAgentVisualId = 0x504100;
inline constexpr int kAgentPillId = 0x504101;

class AgentVisual : public views::View, public views::ViewObserver {
 public:
  METADATA_HEADER(AgentVisual, views::View)
 public:
  explicit AgentVisual(BrowserView* owner) : owner_(owner) {
    SetID(kAgentVisualId);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsInvisible(true);
    observation_.Observe(owner);
    SetBoundsRect(owner->GetLocalBounds());
    timer_.Start(FROM_HERE, base::Milliseconds(60), this, &AgentVisual::Tick);
  }
  void Update(const std::string& action, int x, int y) {
    action_ = base::UTF8ToUTF16(action);
    position_ = gfx::Point(x, y);
    SchedulePaint();
  }

 private:
  void Tick() {
    phase_ += .12f;
    if (IsDrawn())
      SchedulePaint();
  }
  void OnViewBoundsChanged(views::View*) override {
    SetBoundsRect(owner_->GetLocalBounds());
  }
  void OnViewIsDeleting(views::View*) override { observation_.Reset(); }
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    const float pulse = .7f + .3f * std::sin(phase_);
    for (int i = 8; i > 0; --i) {
      flags.setStrokeWidth(i * 1.5f);
      flags.setColor(SkColorSetARGB(
          static_cast<int>((12 + (8 - i) * 4) * pulse), 40, 118, 245));
      gfx::RectF border(GetLocalBounds());
      border.Inset(2);
      canvas->DrawRoundRect(border, 12, flags);
    }
    if (!action_.empty() && position_.x() >= 0 && position_.y() >= 0) {
      // API coordinates are CSS pixels in the actual page viewport. The
      // contents container can have additional native insets or split views,
      // so convert from the compositor view's screen bounds, including zoom.
      auto* contents = owner_->GetActiveWebContents();
      auto* page_view =
          contents ? contents->GetRenderWidgetHostView() : nullptr;
      if (!page_view)
        return;
      const double zoom = blink::ZoomLevelToZoomFactor(
          zoom::ZoomController::GetZoomLevelForWebContents(contents));
      gfx::Point point = page_view->GetViewBounds().origin();
      point.Offset(static_cast<int>(std::lround(position_.x() * zoom)),
                   static_cast<int>(std::lround(position_.y() * zoom)));
      views::View::ConvertPointFromScreen(this, &point);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(SkColorSetARGB(180, 38, 113, 237));
      canvas->DrawCircle(gfx::PointF(point), 7 + 2 * pulse, flags);
      gfx::Rect tip(point.x() + 14, point.y() + 10, 160, 30);
      tip.AdjustToFit(GetLocalBounds());
      canvas->FillRect(tip, SkColorSetARGB(240, 255, 255, 255));
      canvas->DrawStringRectWithFlags(action_, gfx::FontList(),
                                      SkColorSetRGB(44, 53, 66), tip,
                                      gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }
  const raw_ptr<BrowserView> owner_;
  gfx::Point position_{-1, -1};
  std::u16string action_;
  float phase_ = 0;
  base::RepeatingTimer timer_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
};

BEGIN_METADATA(AgentVisual)
END_METADATA

class TakeoverButton : public views::Button {
 public:
  METADATA_HEADER(TakeoverButton, views::Button)
 public:
  explicit TakeoverButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetPreferredSize(gfx::Size(56, 28));
    GetViewAccessibility().SetName(u"接管");
  }

 private:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    SchedulePaint();
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    bounds.Inset(0.5f);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetARGB(GetState() == STATE_PRESSED   ? 38
                                  : GetState() == STATE_HOVERED ? 27
                                                                : 15,
                                  255, 255, 255));
    canvas->DrawRoundRect(bounds, 8, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(HasFocus() ? SkColorSetARGB(180, 121, 174, 255)
                              : SkColorSetARGB(32, 255, 255, 255));
    canvas->DrawRoundRect(bounds, 8, flags);
    canvas->DrawStringRectWithFlags(
        u"接管",
        panda_space_overview::OverviewFont(12).DeriveWithWeight(
            gfx::Font::Weight::MEDIUM),
        SkColorSetRGB(244, 247, 252), GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
};
BEGIN_METADATA(TakeoverButton)
END_METADATA

class AgentPill : public views::View, public views::ViewObserver {
 public:
  METADATA_HEADER(AgentPill, views::View)
 public:
  explicit AgentPill(BrowserView* owner) : owner_(owner) {
    SetID(kAgentPillId);
    // Stay above the native page on a transparent layer; text uses grayscale
    // rendering so it never samples the page beneath the rounded surface.
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetBackground(views::CreateRoundedRectBackground(
        SkColorSetARGB(244, 38, 46, 59), 16));
    icon_ = AddChildView(std::make_unique<views::View>());
    icon_->SetBackground(views::CreateRoundedRectBackground(
        SkColorSetARGB(15, 255, 255, 255), 8));
    spinner_ = icon_->AddChildView(std::make_unique<views::Throbber>(14));
    spinner_->SetColorId(ui::kColorRefPrimary80);
    icon_->SetCanProcessEventsWithinSubtree(false);
    const auto& config =
        content::panda::GetSpaceConfig(owner->GetProfile()->GetPath());
    const std::string display_name =
        panda_space_overview::InstanceDisplayName(config);
    const std::string title = config.template_name.empty()
                                  ? display_name
                                  : config.template_name + " · " + display_name;
    name_ = panda_space_overview::AddLabel(this, base::UTF8ToUTF16(title),
                                           SkColorSetRGB(246, 248, 252));
    name_->SetFontList(panda_space_overview::OverviewFont(13).DeriveWithWeight(
        gfx::Font::Weight::MEDIUM));
    name_->SetElideBehavior(gfx::ELIDE_TAIL);
    name_->SetCanProcessEventsWithinSubtree(false);
    status_ = panda_space_overview::AddLabel(this, u"Agent 正在控制",
                                             SkColorSetRGB(140, 184, 247));
    status_->SetFontList(panda_space_overview::OverviewFont(11));
    status_->SetCanProcessEventsWithinSubtree(false);
    takeover_ = AddChildView(std::make_unique<TakeoverButton>(
        base::BindRepeating(&AgentPill::TakeOver, base::Unretained(this))));
    takeover_->SetTooltipText(u"暂停 Agent，手动操作当前实例");
    const int text_width =
        std::max(gfx::GetStringWidth(name_->GetText(), name_->font_list()),
                 gfx::GetStringWidth(status_->GetText(), status_->font_list()));
    preferred_width_ = std::clamp(126 + text_width, 236, 420);
    SetPreferredSize(gfx::Size(preferred_width_, 46));
    observation_.Observe(owner);
    spinner_->Start();
    Position();
  }

 private:
  void AddedToWidget() override {
    views::View::AddedToWidget();
    Position();
  }
  void Position() {
    const int pill_width =
        std::min(preferred_width_, std::max(0, owner_->width() - 32));
    SetBounds(std::max(0, (owner_->width() - pill_width) / 2),
              std::max(0, owner_->height() - 64), pill_width, 46);
  }
  void Layout(PassKey) override {
    icon_->SetBounds(12, 11, 24, 24);
    spinner_->SetBounds(5, 5, 14, 14);
    const int text_width = std::max(0, width() - 126);
    name_->SetBounds(46, 7, text_width, 17);
    status_->SetBounds(46, 24, text_width, 15);
    takeover_->SetBounds(std::max(0, width() - 68), 9, 56, 28);
    LayoutSuperclass<views::View>(this);
  }
  void OnViewBoundsChanged(views::View*) override { Position(); }
  void OnViewIsDeleting(views::View*) override { observation_.Reset(); }
  void TakeOver() {
    const auto& config =
        content::panda::GetSpaceConfig(owner_->GetProfile()->GetPath());
    Emit("agentTakeover",
         base::DictValue().Set("instanceId", config.instance_id));
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserView> owner) {
                         if (owner)
                           PandaSetSpaceAgentState(owner->browser(), false, "",
                                                   -1, -1);
                       },
                       owner_->GetAsWeakPtr()));
  }
  const raw_ptr<BrowserView> owner_;
  int preferred_width_ = 236;
  raw_ptr<views::View> icon_ = nullptr;
  raw_ptr<views::Throbber> spinner_ = nullptr;
  raw_ptr<views::Label> name_ = nullptr;
  raw_ptr<views::Label> status_ = nullptr;
  raw_ptr<TakeoverButton> takeover_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
};

BEGIN_METADATA(AgentPill)
END_METADATA

}  // namespace panda_space_controls

void PandaSetSpaceActionHandler(PandaSpaceActionHandler handler) {
  panda_space_controls::ActionHandler() = std::move(handler);
}
void PandaShowSpaceOverview(BrowserWindowInterface* browser) {
  if (auto* view = BrowserView::GetBrowserViewForBrowser(browser)) {
    PandaOpenSpaceOverview(view, panda_space_controls::CreateInstanceAction());
  }
}
bool PandaSpaceOverviewIsVisible(const BrowserWindowInterface* browser) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  return view && PandaSpaceOverviewVisible(view);
}
int PandaSpaceOverviewNonClientHitTest(BrowserWindowInterface* browser,
                                       const gfx::Point& point) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  return view ? panda_space_overview::NonClientHitTest(view, point) : HTNOWHERE;
}
void PandaRefreshSpaceIdentity(BrowserWindowInterface* browser) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!view)
    return;
  auto* control = view->GetViewByID(0x504102);
  if (!control ||
      !static_cast<panda_space_controls::Control*>(control)->RefreshIdentity())
    return;
  for (const auto& [owner, overview] : panda_space_overview::OpenOverviews())
    if (overview)
      PandaRefreshSpaceOverview(owner);
}
void PandaSetSpaceAgentState(BrowserWindowInterface* browser,
                             bool active,
                             const std::string& action,
                             int x,
                             int y) {
  const auto& config =
      content::panda::GetSpaceConfig(browser->GetProfile()->GetPath());
  const bool changed = active ? content::panda::ActiveAgentInstances()
                                    .insert(config.instance_id)
                                    .second
                              : content::panda::ActiveAgentInstances().erase(
                                    config.instance_id) != 0;
  // Pointer/action updates repaint only the native visual; a status transition
  // updates existing badges and never replaces cards during mouse capture.
  if (changed) {
    for (const auto& [owner, overview] : panda_space_overview::OpenOverviews())
      if (overview)
        overview->RefreshAgentState(config.instance_id, active);
  }
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!view)
    return;
  auto* visual = view->GetViewByID(panda_space_controls::kAgentVisualId);
  auto* pill = view->GetViewByID(panda_space_controls::kAgentPillId);
  if (!active) {
    if (visual)
      view->RemoveChildViewT(visual);
    if (pill)
      view->RemoveChildViewT(pill);
    return;
  }
  if (!visual)
    visual = view->AddChildView(
        std::make_unique<panda_space_controls::AgentVisual>(view));
  static_cast<panda_space_controls::AgentVisual*>(visual)->Update(action, x, y);
  if (!pill)
    pill = view->AddChildView(
        std::make_unique<panda_space_controls::AgentPill>(view));
}
#endif
