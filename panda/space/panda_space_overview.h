// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_OVERVIEW_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_OVERVIEW_H_

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_shader.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/layout/browser_view_layout_params.h"
#include "chrome/browser/ui/views/frame/panda_space_window_display.h"
#include "chrome/browser/ui/views/frame/panda_space_ui.h"
#include "components/vector_icons/vector_icons.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/panda_space_config.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/hit_test.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/compositor_extra/shadow.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/size_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/accessible_pane_view.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/controls/throbber.h"
#include "ui/views/focus/external_focus_tracker.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_shadow.h"
#include "ui/views/widget/widget_observer.h"

// This is an in-process native Views overview, not a screencast. The selected
// Browser/Profile remains the owner of its real WebContents, input and tabs.
// Only a reduced native thumbnail is copied into an overview card.
namespace panda_space_overview {

inline constexpr SkColor kSurface = SkColorSetRGB(247, 248, 250);
inline constexpr SkColor kText = SkColorSetRGB(34, 39, 49);
inline constexpr SkColor kMuted = SkColorSetRGB(113, 119, 131);
inline constexpr SkColor kRule = SkColorSetRGB(228, 231, 236);
inline constexpr SkColor kBlue = SkColorSetRGB(38, 113, 237);

using CreateInstanceCallback = base::RepeatingCallback<void(std::string)>;

class Overview;
inline auto& OpenOverviews() {
  static base::NoDestructor<std::map<BrowserView*, base::WeakPtr<Overview>>>
      open;
  return *open;
}

struct Instance {
  std::string id;
  std::string template_id;
  std::string template_name;
  std::string name;
  std::string exit_ip;
  int tab_count = 0;
  bool agent_active = false;
  SkColor color = kBlue;
  base::WeakPtr<content::WebContents> contents;
  base::WeakPtr<BrowserView> owner;
};

// UI-only ordinals are shared by overview windows and retained for this native
// host lifetime, so removing one instance never renumbers the remaining cards.
inline std::string InstanceDisplayName(
    const content::panda::SpaceConfig& config) {
  if (!config.name.empty() && config.name != config.template_name)
    return config.name;
  static base::NoDestructor<
      std::map<std::string, std::map<std::string, size_t>>>
      numbers;
  auto& template_numbers = (*numbers)[config.template_id];
  const size_t number =
      template_numbers
          .try_emplace(config.instance_id, template_numbers.size() + 1)
          .first->second;
  return "实例 " + std::string(number < 10 ? "0" : "") +
         base::NumberToString(number);
}

inline gfx::FontList OverviewFont(int size) {
  const gfx::FontList font;
  return font.DeriveWithSizeDelta(size - font.GetFontSize());
}

inline views::Label* AddLabel(views::View* parent,
                              const std::u16string& text,
                              SkColor color = kText,
                              bool bold = false) {
  auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
  // These labels are also used by transparent native overlays. Grayscale text
  // does not sample the page behind a rounded/translucent compositor layer.
  label->SetSubpixelRenderingEnabled(false);
  label->SetAutoColorReadabilityEnabled(false);
  label->SetFontList(OverviewFont(14));
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetEnabledColor(color);
  label->SetElideBehavior(gfx::ELIDE_TAIL);
  if (bold) {
    label->SetFontList(
        label->font_list().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  }
  return label;
}

// A tiny native overview decoration. Its title and host come from the real
// active WebContents; it never captures a window or changes the page viewport.
class NativePreviewChrome : public views::View {
 public:
  METADATA_HEADER(NativePreviewChrome, views::View)
 public:
  void Update(content::WebContents* contents) {
    std::u16string title;
    std::string host;
    if (contents) {
      title = contents->GetTitle();
      const auto& url = contents->GetVisibleURL();
      if (url.has_host()) {
        host = url.host();
        if (!url.port().empty())
          host += ":" + std::string(url.port());
      } else if (url.SchemeIs("about")) {
        host = "about:" + std::string(url.path());
      } else if (!url.scheme().empty()) {
        host = std::string(url.scheme()) + ":";
      }
    }
    if (title_ == title && host_ == host)
      return;
    title_ = std::move(title);
    host_ = std::move(host);
    SchedulePaint();
  }

 private:
  void DrawPreviewText(gfx::Canvas* canvas, const std::u16string& text,
                       SkColor color, const gfx::Rect& bounds) {
    canvas->Save();
    canvas->ClipRect(bounds);
#if BUILDFLAG(IS_WIN)
    canvas->Scale(.5f, .5f);
    const gfx::Rect scaled(bounds.x()*2, bounds.y()*2,
                           bounds.width()*2, bounds.height()*2);
    canvas->DrawStringRectWithFlags(text, OverviewFont(10), color, scaled,
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
#else
    canvas->DrawStringRectWithFlags(text, OverviewFont(5), color, bounds,
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
#endif
    canvas->Restore();
  }
  void OnPaint(gfx::Canvas* canvas) override {
    canvas->Save();
    // Round only the top corners; the page image directly joins the address
    // row.
    const gfx::Rect clip_bounds(0, 0, width(), height() + 16);
    canvas->ClipPath(SkPath::RRect(gfx::RectToSkRect(clip_bounds), 8, 8), true);
    canvas->FillRect(GetLocalBounds(), SkColorSetRGB(246, 247, 249));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetRGB(199, 204, 212));
    for (int x : {5, 9, 13})
      canvas->DrawCircle(gfx::PointF(x, 3.5f), 1, flags);
    const int tab_width = std::min(124, std::max(28, width() / 3));
    flags.setColor(SK_ColorWHITE);
    canvas->DrawRoundRect(gfx::RectF(22, 1, tab_width, 6.5f), 2, flags);
    DrawPreviewText(canvas, title_, SkColorSetRGB(87, 94, 106),
                    gfx::Rect(27, 0, tab_width - 14, 8));
    const SkColor icon = SkColorSetRGB(159, 167, 179);
    canvas->DrawLine(gfx::PointF(7, 9), gfx::PointF(5, 11), icon);
    canvas->DrawLine(gfx::PointF(5, 11), gfx::PointF(7, 13), icon);
    canvas->DrawLine(gfx::PointF(12, 9), gfx::PointF(14, 11), icon);
    canvas->DrawLine(gfx::PointF(14, 11), gfx::PointF(12, 13), icon);
    flags.setColor(icon);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(.6f);
    canvas->DrawCircle(gfx::PointF(21, 11), 1.5f, flags);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    flags.setColor(SkColorSetRGB(235, 238, 242));
    canvas->DrawRoundRect(gfx::RectF(29, 8, std::max(0, width() - 42), 5), 2,
                          flags);
    DrawPreviewText(canvas, base::UTF8ToUTF16(host_),
        SkColorSetRGB(100, 107, 119),
        gfx::Rect(34, 7, std::max(0, width() - 53), 7));
    canvas->Restore();
  }
  std::u16string title_;
  std::string host_;
};
BEGIN_METADATA(NativePreviewChrome)
END_METADATA

// A real compositor image, cropped to fill the preview from the top. It is
// never a fake webpage, an external frame stream, or a viewport override.
class NativePreview : public views::View {
 public:
  METADATA_HEADER(NativePreview, views::View)
 public:
  void SetImage(gfx::ImageSkia image) {
    image_ = std::move(image);
    SchedulePaint();
  }
  bool HasImage() const { return !image_.isNull(); }

 private:
  void OnPaint(gfx::Canvas* canvas) override {
    if (image_.isNull() || width() <= 0 || height() <= 0)
      return;
    const double scale =
        std::max(static_cast<double>(width()) / image_.width(),
                 static_cast<double>(height()) / image_.height());
    const int source_width = std::max(
        1, std::min(image_.width(), static_cast<int>(width() / scale)));
    const int source_height = std::max(
        1, std::min(image_.height(), static_cast<int>(height() / scale)));
    canvas->Save();
    const gfx::Rect clip_bounds(0, -8, width(), height() + 8);
    canvas->ClipPath(SkPath::RRect(gfx::RectToSkRect(clip_bounds), 8, 8), true);
    canvas->DrawImageInt(image_, (image_.width() - source_width) / 2, 0,
                         source_width, source_height, 0, 0, width(), height(),
                         true);
    canvas->Restore();
  }
  gfx::ImageSkia image_;
};
BEGIN_METADATA(NativePreview)
END_METADATA

class TemplatePill : public views::Button {
 public:
  METADATA_HEADER(TemplatePill, views::Button)
 public:
  explicit TemplatePill(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
  }
  void Update(std::u16string text, int count, bool selected) {
    if (text_ == text && count_ == count && selected_ == selected)
      return;
    text_ = std::move(text);
    count_ = count;
    selected_ = selected;
    const int text_width = gfx::GetStringWidth(text_, OverviewFont(14));
    preferred_width_ = count < 0 ? 106 : text_width + 28 + 8 + 24;
    SetPreferredSize(gfx::Size(preferred_width_, 36));
    GetViewAccessibility().SetName(
        text_ + (count < 0
                     ? std::u16string()
                     : u"，" + base::NumberToString16(count) + u" 个实例"));
    SchedulePaint();
  }
  gfx::Size GetMinimumSize() const override {
    return gfx::Size(preferred_width_, 36);
  }

 private:
  void StateChanged(ButtonState previous) override {
    views::Button::StateChanged(previous);
    SchedulePaint();
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(selected_                     ? SkColorSetRGB(34, 39, 49)
                   : GetState() == STATE_HOVERED ? SkColorSetRGB(237, 240, 244)
                                                 : SK_ColorTRANSPARENT);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 16, flags);
    gfx::Rect text_bounds = GetLocalBounds();
    text_bounds.Inset(gfx::Insets::VH(0, 14));
    if (count_ >= 0)
      text_bounds.set_width(std::max(0, text_bounds.width() - 32));
    canvas->DrawStringRectWithFlags(
        text_, OverviewFont(14), selected_ ? SK_ColorWHITE : kMuted,
        text_bounds,
        (count_ < 0 ? gfx::Canvas::TEXT_ALIGN_CENTER
                    : gfx::Canvas::TEXT_ALIGN_LEFT) |
            gfx::Canvas::NO_SUBPIXEL_RENDERING);
    if (count_ >= 0) {
      gfx::Rect badge(width() - 38, 7, 24, 22);
      flags.setColor(selected_ ? SkColorSetARGB(45, 255, 255, 255)
                               : SkColorSetRGB(232, 235, 239));
      canvas->DrawRoundRect(gfx::RectF(badge), 7, flags);
      canvas->DrawStringRectWithFlags(
          base::NumberToString16(count_), OverviewFont(13),
          selected_ ? SK_ColorWHITE : SkColorSetRGB(80, 87, 100), badge,
          gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }
  std::u16string text_;
  int count_ = -2;
  bool selected_ = false;
  int preferred_width_ = 106;
};
BEGIN_METADATA(TemplatePill)
END_METADATA

class ShortcutHud : public views::View {
 public:
  METADATA_HEADER(ShortcutHud, views::View)
 public:
  ShortcutHud() {
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsInvisible(true);
  }

 private:
  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetARGB(230, 255, 255, 255));
    gfx::RectF bounds(GetLocalBounds());
    bounds.Inset(.5f);
    canvas->DrawRoundRect(bounds, 14, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(kRule);
    canvas->DrawRoundRect(bounds, 14, flags);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    flags.setColor(SkColorSetRGB(235, 237, 241));
    gfx::Rect keys(15, 12, 42, 24);
    canvas->DrawRoundRect(gfx::RectF(keys), 6, flags);
    canvas->DrawStringRectWithFlags(
#if BUILDFLAG(IS_WIN)
        u"Alt+S", OverviewFont(10), kText, keys,
#else
        u"⌥ S", OverviewFont(13), kText, keys,
#endif
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->DrawStringRectWithFlags(
        u"切换实例 · Esc 返回浏览",
        OverviewFont(13), kMuted,
        gfx::Rect(67, 0, std::max(0, width() - 78), height()),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
};
BEGIN_METADATA(ShortcutHud)
END_METADATA

class InstanceCard : public views::Button, public content::WebContentsObserver {
 public:
  METADATA_HEADER(InstanceCard, views::Button)
 public:
  InstanceCard(PressedCallback callback,
               const Instance& instance,
               bool selected)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    preview_ = AddChildView(std::make_unique<views::View>());
    preview_->SetBackground(
        views::CreateRoundedRectBackground(SK_ColorWHITE, 10));
    shadow_ = std::make_unique<views::ViewShadow>(preview_, 1);
    shadow_->SetRoundedCornerRadius(10);
    // A faint contact shadow, not the Material floating-surface elevation.
    shadow_->shadow()->SetElevationToColorsMap(
        {{1, {SkColorSetARGB(10, 0, 0, 0), SkColorSetARGB(6, 0, 0, 0)}}});
    chrome_ = preview_->AddChildView(std::make_unique<NativePreviewChrome>());
    image_ = preview_->AddChildView(std::make_unique<NativePreview>());
    empty_ = AddLabel(preview_, u"正在准备预览", kMuted);
    empty_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    agent_ = preview_->AddChildView(std::make_unique<views::View>());
    agent_spinner_ =
        agent_->AddChildView(std::make_unique<views::Throbber>(14));
    agent_spinner_->SetColorId(ui::kColorSysPrimary);
    agent_text_ = AddLabel(agent_, u"Agent 运行中", kBlue);
    agent_text_->SetFontList(OverviewFont(13));
    agent_->SetBackground(
        views::CreateRoundedRectBackground(SK_ColorWHITE, 12));
    agent_->SetBorder(views::CreateRoundedRectBorder(1, 12, kRule));
    dot_ = AddChildView(std::make_unique<views::View>());
    name_ = AddLabel(this, std::u16string(), kText, true);
    name_->SetFontList(
        OverviewFont(16).DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
    count_ = AddLabel(this, std::u16string(), kMuted);
    count_->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
    detail_ = AddLabel(this, std::u16string(), kMuted);
    for (const auto& child : children())
      child->SetCanProcessEventsWithinSubtree(false);
    Update(instance, selected);
  }
  ~InstanceCard() override {
    Observe(nullptr);
    SetPreviewsActive(false);
  }
  void Update(const Instance& instance, bool selected) {
    selected_ = selected;
    owner_ = instance.owner;
    if (name_->GetText() != base::UTF8ToUTF16(instance.name))
      name_->SetText(base::UTF8ToUTF16(instance.name));
    const auto count = base::NumberToString16(instance.tab_count) + u" 个页签";
    if (count_->GetText() != count)
      count_->SetText(count);
    const auto detail = base::UTF8ToUTF16(
        instance.template_name + " · " +
        (instance.exit_ip.empty() ? "尚未检测出口 IP" : instance.exit_ip));
    if (detail_->GetText() != detail)
      detail_->SetText(detail);
    dot_->SetBackground(views::CreateRoundedRectBackground(instance.color, 6));
    SetTooltipText(base::UTF8ToUTF16(instance.template_name + "\n" +
                                     instance.name + "\n" + instance.exit_ip));
    GetViewAccessibility().SetName(base::UTF8ToUTF16(
        instance.name + "，" + instance.template_name + "，" +
        instance.exit_ip + "，" + base::NumberToString(instance.tab_count) +
        " 个页签"));
    SetAgentActive(instance.agent_active);
    if (web_contents() != instance.contents.get()) {
      const bool resume = previews_active_;
      SetPreviewsActive(false);
      Observe(instance.contents.get());
      captured_native_preview_ = false;
      image_->SetImage(gfx::ImageSkia());
      empty_->SetVisible(true);
      SetPreviewsActive(resume);
    }
    chrome_->Update(web_contents());
    UpdateBorder();
  }
  void SetAgentActive(bool active) {
    if (agent_active_ == active && agent_->GetVisible() == active)
      return;
    agent_active_ = active;
    agent_->SetVisible(active);
    UpdateAgentSpinner();
    UpdateBorder();
  }
  void SetPreviewsActive(bool active) {
    if (active == previews_active_)
      return;
    previews_active_ = active;
    UpdateAgentSpinner();
    if (!active) {
      weak_factory_.InvalidateWeakPtrs();
      subscription_.reset();
      thumbnail_.reset();
      copy_pending_ = false;
      waiting_for_surface_ = false;
      capture_scheduled_ = false;
      capture_deadline_.Stop();
      surface_capture_.RunAndReset();
      compositor_capture_.RunAndReset();
      return;
    }
    // Keep the last frame for instant reopening, but request a fresh native
    // surface every time the overview becomes visible again.
    captured_native_preview_ = false;
    native_failure_count_ = 0;
    if (web_contents()) {
      if (auto* helper = ThumbnailTabHelper::FromWebContents(web_contents())) {
        thumbnail_ = helper->thumbnail();
        subscription_ = thumbnail_->Subscribe();
        subscription_->SetSizeHint(gfx::Size(720, 405));
        subscription_->SetUncompressedImageCallback(base::BindRepeating(
            &InstanceCard::OnThumbnail, weak_factory_.GetWeakPtr()));
        thumbnail_->RequestThumbnailImage();
      }
    }
    RequestPreview();
  }

 private:
  void UpdateAgentSpinner() {
    if (agent_active_ && previews_active_) {
      agent_spinner_->Start();
    } else {
      agent_spinner_->Stop();
    }
  }
  void DidStartNavigation(content::NavigationHandle* navigation) override {
    if (!navigation->IsInPrimaryMainFrame() || navigation->IsSameDocument())
      return;
    captured_native_preview_ = false;
    ++preview_generation_;
    // A new title/URL must never be paired with the preceding document image.
    image_->SetImage(gfx::ImageSkia());
    empty_->SetText(u"正在准备预览");
    empty_->SetVisible(true);
  }
  void WebContentsDestroyed() override {
    SetPreviewsActive(false);
    FinishCapture();
    Observe(nullptr);
  }
  void TitleWasSet(content::NavigationEntry*) override {
    chrome_->Update(web_contents());
  }
  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (navigation->IsInPrimaryMainFrame())
      chrome_->Update(web_contents());
  }
  void DidStopLoading() override {
    chrome_->Update(web_contents());
    captured_native_preview_ = false;
    ++preview_generation_;
    RequestPreview();
  }
  void DidFirstVisuallyNonEmptyPaint() override {
    captured_native_preview_ = false;
    ++preview_generation_;
    RequestPreview();
  }
  void OnVisibilityChanged(content::Visibility) override { RequestPreview(); }
  void RenderViewReady() override { RequestPreview(); }
  void RequestPreview() {
    if (!previews_active_ || captured_native_preview_ || copy_pending_ ||
        capture_scheduled_)
      return;
    capture_scheduled_ = true;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&InstanceCard::CaptureNativePreview,
                                  weak_factory_.GetWeakPtr()));
  }
  void CaptureNativePreview() {
    capture_scheduled_ = false;
    if (!previews_active_ || copy_pending_ || captured_native_preview_ ||
        !web_contents())
      return;
    auto* view = web_contents()->GetRenderWidgetHostView();
    if (!view) {
      TracePreview("noRenderView", false);
      return;
    }
    copy_pending_ = true;
    waiting_for_surface_ = false;
    surface_retry_requested_ = false;
    const size_t request = ++capture_request_;
    const size_t generation = preview_generation_;
    capture_generation_ = generation;
    // Acquire BEFORE testing surface availability: an off-screen native
    // window may never have produced a surface. HiddenButPainting allows the
    // renderer to draw without showing/focusing an NSWindow or telling the
    // document it is visible. Empty size preserves the real page viewport.
#if BUILDFLAG(IS_MAC)
    // The native Widget's parent compositor otherwise stays suspended while
    // its NSWindow is hidden, even though the renderer is HiddenButPainting.
    // This scoped native bridge never shows/orders/focuses the OS window.
    const gfx::NativeWindow owner_window =
        owner_ && owner_->GetWidget() ? owner_->GetWidget()->GetNativeWindow()
                                     : gfx::NativeWindow();
    compositor_capture_ = PandaAcquireSpaceCompositorForCapture(
        web_contents()->GetTopLevelNativeWindow(), owner_window);
#endif
    surface_capture_ = web_contents()->IncrementCapturerCount(
        gfx::Size(), /*stay_hidden=*/true, /*stay_awake=*/false,
        /*is_activity=*/false);
    // A watchdog bounds the renderer roundtrip plus the one-off native copy;
    // it never blocks the UI thread or delays an already available frame.
    capture_deadline_.Start(
        FROM_HERE, base::Seconds(4),
        base::BindOnce(&InstanceCard::OnCaptureDeadline,
                       weak_factory_.GetWeakPtr(), request));
    view->GetRenderWidgetHost()->InsertVisualStateCallback(
        base::BindPostTaskToCurrentDefault(base::BindOnce(
            &InstanceCard::OnVisualStateReady, weak_factory_.GetWeakPtr(),
            request, generation)));
  }
  void OnVisualStateReady(size_t request, size_t generation, bool success) {
    TracePreview("visualReady", success);
    if (!copy_pending_ || request != capture_request_)
      return;
    if (!previews_active_ || !success || !web_contents() ||
        generation != preview_generation_) {
      FinishCapture();
      if (generation != preview_generation_)
        RequestPreview();
      return;
    }
    auto* view = web_contents()->GetRenderWidgetHostView();
    if (!view || !view->IsSurfaceAvailableForCopy()) {
      TracePreview("surfaceUnavailable", false);
      // Keep both scopes until a real native thumbnail arrives, or the
      // watchdog expires. VisualState can precede Viz surface activation.
      waiting_for_surface_ = true;
      return;
    }
    const gfx::Size source = view->GetViewBounds().size();
    if (source.IsEmpty()) {
      TracePreview("emptyBounds", false);
      waiting_for_surface_ = true;
      return;
    }
    waiting_for_surface_ = false;
    const double scale =
        std::min(960.0 / source.width(), 540.0 / source.height());
    const gfx::Size target(
        std::max(1, static_cast<int>(source.width() * scale)),
        std::max(1, static_cast<int>(source.height() * scale)));
    // DelegatedFrameHost's native CopyFromSurface path already owns a
    // ScopedKeepSurfaceAlive until its result. No CDP/video stream is involved.
    view->CopyFromSurface(
        gfx::Rect(), target, base::Seconds(2),
        base::BindPostTaskToCurrentDefault(
            base::BindOnce(&InstanceCard::OnNativePreview,
                           weak_factory_.GetWeakPtr(), request, generation)));
  }
  void FinishCapture() {
    capture_deadline_.Stop();
    copy_pending_ = false;
    waiting_for_surface_ = false;
    surface_capture_.RunAndReset();
    compositor_capture_.RunAndReset();
  }
  void OnCaptureDeadline(size_t request) {
    if (!copy_pending_ || request != capture_request_)
      return;
    TracePreview("deadline", false);
    FinishCapture();
    if (!image_->HasImage())
      empty_->SetText(u"暂无页面预览");
  }
  void OnNativePreview(size_t request, size_t generation,
                       const content::CopyFromSurfaceResult& result) {
    if (!copy_pending_ || request != capture_request_)
      return;
    const bool usable = result.has_value() && !result->bitmap.drawsNothing();
    TracePreview("copyResult", usable);
    const bool current_generation = generation == preview_generation_;
    if (usable && current_generation)
      captured_native_preview_ = true;
    FinishCapture();
    // A completed old copy must not overwrite the current document's image.
    if (usable && current_generation)
      SetPreview(gfx::ImageSkia::CreateFrom1xBitmap(result->bitmap));
    // One retry covers a surface replacement between activation and copying;
    // failed/closed/crashed renderers never create a continuous capture loop.
    if (generation != preview_generation_ ||
        (!usable && ++native_failure_count_ < 2))
      RequestPreview();
  }
  void TracePreview(const char* stage, bool success) {
    if (!base::CommandLine::ForCurrentProcess()->HasSwitch(
            "panda-native-space-diagnostics"))
      return;
    static size_t samples = 0;
    if (samples++ >= 256)
      return;
    std::fprintf(stderr,
                 "PANDA_SPACE_PREVIEW {\"stage\":\"%s\",\"success\":%s,"
                 "\"parentScopeActive\":%s,\"contentsScopeActive\":%s,"
                 "\"copyPending\":%s}\n",
                 stage, success ? "true" : "false",
                 compositor_capture_ ? "true" : "false",
                 surface_capture_ ? "true" : "false",
                 copy_pending_ ? "true" : "false");
  }
  void OnThumbnail(gfx::ImageSkia image) {
    // ThumbnailImage can return a cached preceding document and has no URL or
    // generation token. Use it only as a native frame-ready signal; the pixels
    // shown here always come from our generation-checked one-off surface copy.
    if (image.isNull() || !previews_active_ || !copy_pending_ ||
        !waiting_for_surface_ || surface_retry_requested_)
      return;
    waiting_for_surface_ = false;
    surface_retry_requested_ = true;
    TracePreview("surfaceReadyRetry", true);
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&InstanceCard::OnVisualStateReady,
                       weak_factory_.GetWeakPtr(), capture_request_,
                       capture_generation_, true));
  }
  void SetPreview(gfx::ImageSkia image) {
    if (image.isNull())
      return;
    image_->SetImage(std::move(image));
    empty_->SetVisible(false);
  }
  void StateChanged(ButtonState previous) override {
    views::Button::StateChanged(previous);
    UpdateBorder();
  }
  void UpdateBorder() {
    preview_->SetBorder(views::CreateRoundedRectBorder(
        selected_ ? 2 : 1, 10,
        selected_ || agent_active_    ? kBlue
        : GetState() == STATE_HOVERED ? SkColorSetRGB(179, 199, 228)
                                      : kRule));
  }
  void Layout(PassKey) override {
    const int preview_height = std::max(80, width() * 9 / 16);
    preview_->SetBounds(0, 0, width(), preview_height);
    constexpr int kChromeHeight = 14;
    chrome_->SetBounds(2, 2, std::max(0, width() - 4), kChromeHeight);
    image_->SetBounds(2, 2 + kChromeHeight, std::max(0, width() - 4),
                      preview_height - 4 - kChromeHeight);
    empty_->SetBounds(12, preview_height / 2 - 10, std::max(0, width() - 24),
                      20);
    agent_->SetBounds(12, preview_height - 38, 128, 26);
    agent_spinner_->SetBounds(9, 6, 14, 14);
    agent_text_->SetBounds(30, 0, 90, 26);
    dot_->SetBounds(4, preview_height + 18, 12, 12);
    const int count_width = std::min(95, width() / 3);
    name_->SetBounds(28, preview_height + 12,
                     std::max(0, width() - count_width - 36), 24);
    count_->SetBounds(width() - count_width, preview_height + 12, count_width,
                      24);
    detail_->SetBounds(28, preview_height + 38, std::max(0, width() - 30), 22);
    LayoutSuperclass<views::Button>(this);
  }
  base::WeakPtr<BrowserView> owner_;
  bool selected_ = false;
  bool agent_active_ = false;
  bool previews_active_ = false;
  bool captured_native_preview_ = false;
  bool copy_pending_ = false;
  bool waiting_for_surface_ = false;
  bool surface_retry_requested_ = false;
  bool capture_scheduled_ = false;
  size_t preview_generation_ = 0;
  size_t capture_request_ = 0;
  size_t capture_generation_ = 0;
  int native_failure_count_ = 0;
  raw_ptr<views::View> preview_ = nullptr;
  raw_ptr<NativePreviewChrome> chrome_ = nullptr;
  raw_ptr<NativePreview> image_ = nullptr;
  raw_ptr<views::Label> empty_ = nullptr;
  raw_ptr<views::View> agent_ = nullptr;
  raw_ptr<views::Throbber> agent_spinner_ = nullptr;
  raw_ptr<views::Label> agent_text_ = nullptr;
  raw_ptr<views::View> dot_ = nullptr;
  raw_ptr<views::Label> name_ = nullptr;
  raw_ptr<views::Label> count_ = nullptr;
  raw_ptr<views::Label> detail_ = nullptr;
  std::unique_ptr<views::ViewShadow> shadow_;
  scoped_refptr<ThumbnailImage> thumbnail_;
  std::unique_ptr<ThumbnailImage::Subscription> subscription_;
  base::ScopedClosureRunner surface_capture_;
  base::ScopedClosureRunner compositor_capture_;
  base::OneShotTimer capture_deadline_;
  base::WeakPtrFactory<InstanceCard> weak_factory_{this};
};

BEGIN_METADATA(InstanceCard)
END_METADATA

// No placeholder action is exposed: this tile exists only when the manager has
// provided a real creation callback.
class CreateCard : public views::Button {
 public:
  METADATA_HEADER(CreateCard, views::Button)
 public:
  explicit CreateCard(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetName(u"新建实例");
    preview_ = AddChildView(std::make_unique<views::View>());
    preview_->SetBackground(
        views::CreateRoundedRectBackground(SkColorSetRGB(244, 245, 247), 10));
    preview_->SetBorder(views::CreateRoundedRectBorder(1, 10, kRule));
    icon_ = preview_->AddChildView(std::make_unique<views::ImageView>(
        ui::ImageModel::FromVectorIcon(kAddIcon, kMuted, 40)));
    label_ = AddLabel(preview_, u"新建实例", kMuted);
    label_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    preview_->SetCanProcessEventsWithinSubtree(false);
  }

 private:
  void StateChanged(ButtonState previous) override {
    views::Button::StateChanged(previous);
    preview_->SetBackground(views::CreateRoundedRectBackground(
        GetState() == STATE_HOVERED ? SkColorSetRGB(238, 241, 246)
                                    : SkColorSetRGB(244, 245, 247),
        10));
  }
  void Layout(PassKey) override {
    const int preview_height = std::max(80, width() * 9 / 16);
    // Match the real preview rectangle; metadata space belongs to the grid
    // cell.
    preview_->SetBounds(0, 0, width(), preview_height);
    icon_->SetBounds(width() / 2 - 20, preview_height / 2 - 30, 40, 40);
    label_->SetBounds(16, preview_height / 2 + 17, std::max(0, width() - 32),
                      24);
    LayoutSuperclass<views::Button>(this);
  }
  raw_ptr<views::View> preview_ = nullptr;
  raw_ptr<views::ImageView> icon_ = nullptr;
  raw_ptr<views::Label> label_ = nullptr;
};

BEGIN_METADATA(CreateCard)
END_METADATA

class Grid : public views::View {
 public:
  METADATA_HEADER(Grid, views::View)
 public:
  Grid() = default;
  void RefreshLayout() {
    PreferredSizeChanged();
    InvalidateLayout();
  }

 private:
  int Columns(int available_width) const {
    return available_width >= 1040 ? 3 : available_width >= 640 ? 2 : 1;
  }
  int VisibleCount() const {
    return static_cast<int>(std::ranges::count_if(
        children(), [](const auto& child) { return child->GetVisible(); }));
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available) const override {
    const int available_width =
        std::max(1, available.width().value_or(width() > 0 ? width() : 1200));
    const int columns = Columns(available_width);
    const int card_width =
        std::max(1, (available_width - (columns - 1) * 28) / columns);
    const int card_height = card_width * 9 / 16 + 72;
    const int rows = (VisibleCount() + columns - 1) / columns;
    return gfx::Size(available_width,
                     rows ? rows * card_height + (rows - 1) * 22 : 0);
  }
  void Layout(PassKey) override {
    const int columns = Columns(width());
    const int card_width =
        std::max(1, (width() - (columns - 1) * 28) / columns);
    const int card_height = card_width * 9 / 16 + 72;
    int index = 0;
    for (const auto& child : children()) {
      if (!child->GetVisible())
        continue;
      child->SetBounds((index % columns) * (card_width + 28),
                       (index / columns) * (card_height + 22), card_width,
                       card_height);
      ++index;
    }
    LayoutSuperclass<views::View>(this);
  }
};

BEGIN_METADATA(Grid)
END_METADATA

class Overview : public views::AccessiblePaneView,
                 public views::ViewObserver,
                 public views::WidgetObserver,
                 public views::TextfieldController,
                 public BrowserCollectionObserver,
                 public TabStripModelObserver,
                 public views::ViewTargeterDelegate {
 public:
  METADATA_HEADER(Overview, views::AccessiblePaneView)
 public:
  explicit Overview(BrowserView* browser_view,
                    CreateInstanceCallback create_instance)
      : browser_view_(browser_view),
        create_instance_(std::move(create_instance)) {
    // Keep Chromium's actual platform caption buttons visible and clickable.
    // Both the paint and event region leave their native rectangle untouched.
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"空间总览");
    GetViewAccessibility().SetIsModal(true);

    title_ = AddLabel(this, u"空间总览", kText, true);
    title_->SetFontList(
        OverviewFont(16).DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
    title_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    title_->SetCanProcessEventsWithinSubtree(false);
    rule_ = AddChildView(std::make_unique<views::View>());
    rule_->SetBackground(views::CreateSolidBackground(kRule));
    rule_->SetCanProcessEventsWithinSubtree(false);
    return_ = AddChildView(views::CreateVectorImageButtonWithNativeTheme(
        base::BindRepeating(&Overview::QueueClose, weak_factory_.GetWeakPtr()),
        vector_icons::kArrowBackIcon, 20));
    return_->SetTooltipText(u"返回浏览（Esc）");
    // Direct mouse/AX focus removes AccessiblePaneView's temporary shortcuts.
    // The return button owns a separate View-managed Esc registration, which
    // stays available while the overview is drawn and needs no manual removal.
    return_->AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));

    filter_scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    ConfigureScroll(filter_scroll_);
#if BUILDFLAG(IS_WIN)
    filter_scroll_->ClipHeightTo(36, 36);
#endif
    filter_scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kHiddenButEnabled);
    filter_scroll_->SetVerticalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    filter_scroll_->SetTreatAllScrollEventsAsHorizontal(true);
    auto filters = std::make_unique<views::BoxLayoutView>();
    filters->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    filters->SetBetweenChildSpacing(12);
    filters_ = filter_scroll_->SetContents(std::move(filters));
    AddFilter(std::string());
    filter_buttons_.at(std::string())->Update(u"全部模板", -1, true);

    search_box_ = AddChildView(std::make_unique<views::View>());
    search_box_->SetBackground(views::CreateRoundedRectBackground(
        SkColorSetARGB(150, 255, 255, 255), 14));
    search_box_->SetBorder(views::CreateRoundedRectBorder(1, 14, kRule));
    search_icon_ = search_box_->AddChildView(std::make_unique<views::ImageView>(
        ui::ImageModel::FromVectorIcon(vector_icons::kSearchIcon, kMuted, 16)));
    search_icon_->SetCanProcessEventsWithinSubtree(false);
    search_ = search_box_->AddChildView(std::make_unique<views::Textfield>());
    search_->set_controller(this);
    search_->SetPlaceholderText(u"搜索实例或 IP");
    search_->GetViewAccessibility().SetName(u"搜索实例或 IP");
    search_->SetBackgroundColor(SK_ColorWHITE);
    search_->SetBackgroundEnabled(false);
    search_->SetTextColor(kText);
    search_->SetFontList(OverviewFont(14));
    search_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));

    empty_ = AddLabel(this, u"没有匹配的实例", kMuted);
    empty_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    empty_->SetCanProcessEventsWithinSubtree(false);
    empty_->SetVisible(false);
    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    ConfigureScroll(scroll_);
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    // The overview scrolls as a single surface without an extra visible rail.
    scroll_->SetVerticalScrollBarMode(
        views::ScrollView::ScrollBarMode::kHiddenButEnabled);
    // Bounded ScrollView already measures Grid at its actual viewport width.
    // Reapplying the unbounded preferred width here would include the vertical
    // scrollbar and crop the last card in layer-backed scrolling.
    grid_ = scroll_->SetContents(std::make_unique<Grid>());
    if (!create_instance_.is_null())
      AddCreateCard();
    footer_ = AddChildView(std::make_unique<ShortcutHud>());

    view_observation_.Observe(browser_view);
    widget_observation_.Observe(browser_view->GetWidget());
    browser_observation_.Observe(GlobalBrowserCollection::GetInstance());
    // Attaching the native overlay is lightweight. Browser enumeration and
    // compositor requests start in the next task, after its first layout.
    SetVisible(false);
  }
  ~Overview() override {
    TabStripModelObserver::StopObservingAll(this);
    tab_models_.clear();
    OpenOverviews().erase(browser_view_);
  }

  base::WeakPtr<Overview> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

  void Show(CreateInstanceCallback create_instance) {
    if (!create_instance.is_null())
      create_instance_ = std::move(create_instance);
    const bool add_create_card = !create_instance_.is_null() && !create_card_;
    if (add_create_card)
      AddCreateCard();
    // Entry points only show the overview. Repeated clicks leave the current
    // selection, focus, thumbnail subscriptions and visible state unchanged.
    if (GetVisible()) {
      SetBoundsRect(browser_view_->GetLocalBounds());
      browser_view_->ReorderChildView(this,
                                      browser_view_->children().size() - 1);
      SchedulePaint();
      if (add_create_card)
        ApplyFilter();
      return;
    }
    closing_ = false;
    SetBoundsRect(browser_view_->GetLocalBounds());
    SetVisible(true);
    browser_view_->ReorderChildView(this, browser_view_->children().size() - 1);
    if (GetFocusManager()) {
      focus_tracker_ = std::make_unique<views::ExternalFocusTracker>(
          this, GetFocusManager());
      SetPaneFocusAndFocusDefault();
    }
    ApplyFilter();
    RefreshMetadata();
  }
  void SetVisible(bool visible) override {
    if (!visible) {
      for (const auto& [id, card] : cards_)
        card->SetPreviewsActive(false);
    }
    views::AccessiblePaneView::SetVisible(visible);
    // The native caption buttons remain outside this overlay. Repaint their
    // existing frame so its background follows the overview only while open.
    if (auto* frame = browser_view_->browser_widget()->GetFrameView())
      frame->SchedulePaint();
    browser_view_->SchedulePaint();
  }
  void QueueClose() {
    QueueAction(std::string(), base::RepeatingClosure());
  }
  void RefreshMetadata() {
    metadata_dirty_ = true;
    if (!GetVisible() || closing_ || refresh_pending_)
      return;
    refresh_pending_ = true;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&Overview::Refresh, weak_factory_.GetWeakPtr()));
  }
  void RefreshAgentState(const std::string& instance_id, bool active) {
    auto instance = instances_.find(instance_id);
    if (instance != instances_.end())
      instance->second.agent_active = active;
    auto card = cards_.find(instance_id);
    if (card != cards_.end())
      card->second->SetAgentActive(active);
  }
  int HitTest(const gfx::Point& point) const {
    if (!GetVisible())
      return HTNOWHERE;
    if (NativeCaptionBounds().Contains(point))
      return HTNOWHERE;
    if (point.y() >= 0 && point.y() < 52 && point.x() >= 120 &&
        !(return_->GetVisible() && return_->bounds().Contains(point))) {
      return HTCAPTION;
    }
    return HTCLIENT;
  }

  void OnWidgetVisibilityChanged(views::Widget*, bool visible) override {
    // Default keeps its overview mounted while the native window is hidden.
    // Do not leave thumbnail subscriptions or HiddenButPainting captures alive
    // merely because this child View's own visible bit remains true.
    for (const auto& [id, card] : cards_)
      card->SetPreviewsActive(visible && GetVisible() && card->GetVisible());
  }
  void OnWidgetDestroying(views::Widget*) override {
    widget_observation_.Reset();
    for (const auto& [id, card] : cards_)
      card->SetPreviewsActive(false);
  }
  void OnViewBoundsChanged(views::View* observed_view) override {
    if (observed_view == browser_view_ && GetVisible())
      SetBoundsRect(observed_view->GetLocalBounds());
  }
  void OnViewIsDeleting(views::View*) override { view_observation_.Reset(); }
  void OnBrowserCreated(BrowserWindowInterface*) override { RefreshMetadata(); }
  void OnBrowserClosed(BrowserWindowInterface*) override { RefreshMetadata(); }
  void OnTabStripModelChanged(TabStripModel*,
                              const TabStripModelChange&,
                              const TabStripSelectionChange&) override {
    RefreshMetadata();
  }
  void OnTabStripModelDestroyed(TabStripModel* model) override {
    tab_models_.erase(model);
    RefreshMetadata();
  }
  void ContentsChanged(views::Textfield*,
                       const std::u16string& new_contents) override {
    search_text_ = base::ToLowerASCII(base::UTF16ToUTF8(new_contents));
    ApplyFilter();
  }
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (accelerator.key_code() == ui::VKEY_ESCAPE) {
      QueueClose();
      return true;
    }
    return views::AccessiblePaneView::AcceleratorPressed(accelerator);
  }

 private:
  static void ConfigureScroll(views::ScrollView* scroll) {
    scroll->SetBackgroundColor(std::nullopt);
    scroll->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    scroll->SetHasFocusIndicator(false);
    scroll->SetDrawOverflowIndicator(false);
    scroll->SetFocusBehavior(FocusBehavior::NEVER);
  }
  gfx::Rect NativeCaptionBounds() const {
    auto* frame = browser_view_->browser_widget()->GetFrameView();
    if (!frame || browser_view_->IsFullscreen())
      return gfx::Rect();
    const auto params = frame->GetBrowserLayoutParams();
    const bool leading = frame->CaptionButtonsOnLeadingEdge();
    const auto& exclusion = leading ? params.leading_exclusion
                                    : params.trailing_exclusion;
    const auto size = gfx::ToCeiledSize(exclusion.content);
    const auto& client = params.visual_client_area;
    const gfx::Rect caption(leading ? client.x() : client.right() - size.width(),
                            client.y(), size.width(), size.height());
    return views::View::ConvertRectToTarget(frame, this, caption);
  }
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    return !NativeCaptionBounds().Contains(rect) &&
           views::ViewTargeterDelegate::DoesIntersectRect(target, rect);
  }
  views::View* GetDefaultFocusableChild() override { return search_; }
  void RemovedFromWidget() override {
    focus_tracker_.reset();
    views::AccessiblePaneView::RemovedFromWidget();
  }
  void Filter(const std::string& template_id) {
    if (selected_template_ == template_id)
      return;
    selected_template_ = template_id;
    UpdateFilters();
    ApplyFilter();
  }
  void Select(const std::string& instance_id) {
    QueueAction(instance_id, base::RepeatingClosure());
  }
  void Create() {
    if (create_instance_.is_null())
      return;
    // Empty means the all-template view: the manager asks for a template.
    QueueAction(std::string(), base::BindRepeating(
                                   [](CreateInstanceCallback callback,
                                      const std::string& template_id) {
                                     callback.Run(template_id);
                                   },
                                   create_instance_, selected_template_));
  }
  void HideOverview() {
    for (const auto& [id, card] : cards_)
      card->SetPreviewsActive(false);
    // AccessiblePaneView::SetVisible checks pane_has_focus() before removing
    // accelerators. A physical click may already have removed pane focus.
    SetVisible(false);
    focus_tracker_.reset();
    closing_ = false;
  }
  void QueueAction(std::string instance_id,
                   base::RepeatingClosure create_instance) {
    if (closing_)
      return;
    closing_ = true;
    // Keep the pressed view alive throughout native mouse dispatch. Hiding,
    // focus changes and management callbacks occur in the next UI task.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<Overview> overview, std::string instance_id,
               base::RepeatingClosure create_instance) {
              if (!overview)
                return;
              auto browser_view = overview->browser_view_->GetAsWeakPtr();
              if (!instance_id.empty()) {
                BrowserWindowInterface* selected = nullptr;
                GlobalBrowserCollection::GetInstance()->ForEach(
                    [&](BrowserWindowInterface* browser) {
                      const auto& config = content::panda::GetSpaceConfig(
                          browser->GetProfile()->GetPath());
                      if (!config.enabled || config.instance_id != instance_id)
                        return true;
                      if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
                        selected = browser;
                        return false;
                      }
                      if (!selected && browser->GetType() ==
                                           BrowserWindowInterface::TYPE_POPUP)
                        selected = browser;
                      return true;
                    },
                    BrowserCollection::Order::kCreation);
                // Select this instance directly. A missing/stale card leaves
                // the overview usable; there is no previous-instance stack.
                if (!selected || !PandaSelectSpaceBrowser(selected)) {
                  overview->closing_ = false;
                  return;
                }
                if (!overview)
                  return;
              }
              if (instance_id.empty() && create_instance.is_null() &&
                  overview->focus_tracker_) {
                overview->focus_tracker_->FocusLastFocusedExternalView();
              }
              // Returning from Default is an explicit human action. It reveals
              // its ordinary native browser, even when no managed instance exists.
              overview->HideOverview();
              if (!create_instance.is_null()) {
                create_instance.Run();
                return;
              }
              if (instance_id.empty() && browser_view)
                browser_view->RestoreFocus();
            },
            weak_factory_.GetWeakPtr(), std::move(instance_id),
            std::move(create_instance)));
  }
  void AddFilter(const std::string& id) {
    filter_buttons_[id] = filters_->AddChildView(
        std::make_unique<TemplatePill>(base::BindRepeating(
            &Overview::Filter, weak_factory_.GetWeakPtr(), id)));
  }
  void AddCreateCard() {
    create_card_ = grid_->AddChildView(std::make_unique<CreateCard>(
        base::BindRepeating(&Overview::Create, weak_factory_.GetWeakPtr())));
  }
  void UpdateFilters() {
    filter_buttons_.at(std::string())
        ->Update(u"全部模板", -1, selected_template_.empty());
    for (const auto& [id, info] : templates_) {
      filter_buttons_.at(id)->Update(base::UTF8ToUTF16(info.first), info.second,
                                     id == selected_template_);
    }
  }
  void ApplyFilter() {
    int visible_count = 0;
    for (const auto& [id, card] : cards_) {
      const auto& instance = instances_.at(id);
      const auto searchable =
          base::ToLowerASCII(instance.name + " " + instance.template_name +
                             " " + instance.exit_ip);
      const bool visible = (selected_template_.empty() ||
                            instance.template_id == selected_template_) &&
                           (search_text_.empty() ||
                            searchable.find(search_text_) != std::string::npos);
      if (card->GetVisible() != visible)
        card->SetVisible(visible);
      card->SetPreviewsActive(GetVisible() && visible && GetWidget() &&
                               GetWidget()->IsVisible());
      visible_count += visible;
    }
    const bool can_create =
        create_card_ && !create_instance_.is_null() && search_text_.empty();
    if (create_card_)
      create_card_->SetVisible(can_create);
    empty_->SetVisible(visible_count == 0 && !can_create && !metadata_dirty_);
    grid_->RefreshLayout();
    InvalidateLayout();
  }
  void Refresh() {
    refresh_pending_ = false;
    if (!GetVisible() || closing_)
      return;
    metadata_dirty_ = false;
    std::vector<Instance> snapshot;
    std::map<std::string, size_t> instance_indexes;
    std::set<TabStripModel*> models;
    std::map<std::string, std::pair<std::string, int>> templates;
    std::map<std::string, SkColor> colors;
    constexpr SkColor palette[] = {kBlue, SkColorSetRGB(25, 181, 107),
                                   SkColorSetRGB(222, 156, 35),
                                   SkColorSetRGB(139, 102, 206)};
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          const auto& config =
              content::panda::GetSpaceConfig(browser->GetProfile()->GetPath());
          if (!config.enabled ||
              (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL &&
               browser->GetType() != BrowserWindowInterface::TYPE_POPUP))
            return true;
          auto* model = browser->GetTabStripModel();
          if (!model)
            return true;
          models.insert(model);
          auto found = instance_indexes.find(config.instance_id);
          if (found != instance_indexes.end()) {
            snapshot[found->second].tab_count += model->count();
            return true;
          }
          const auto template_name =
              config.template_name.empty() ? "工作空间" : config.template_name;
          // Standalone instances have no template ID. Keep them in All rather
          // than reusing its empty-key filter button as a template filter.
          if (!config.template_id.empty()) {
            if (!templates.contains(config.template_id)) {
              colors[config.template_id] =
                  palette[templates.size() % std::size(palette)];
              templates.emplace(config.template_id,
                                std::make_pair(template_name, 0));
            }
            ++templates.at(config.template_id).second;
          }
          instance_indexes.emplace(config.instance_id, snapshot.size());
          Instance instance;
          instance.id = config.instance_id;
          instance.template_id = config.template_id;
          instance.template_name = template_name;
          instance.name = InstanceDisplayName(config);
          instance.exit_ip = config.exit_ip;
          instance.tab_count = model->count();
          instance.agent_active =
              content::panda::ActiveAgentInstances().contains(
                  config.instance_id);
          instance.color = colors.contains(config.template_id)
                               ? colors.at(config.template_id)
                               : kBlue;
          if (auto* contents = model->GetActiveWebContents())
            instance.contents = contents->GetWeakPtr();
          if (auto* owner = BrowserView::GetBrowserViewForBrowser(browser))
            instance.owner = owner->GetAsWeakPtr();
          snapshot.push_back(std::move(instance));
          return true;
        },
        BrowserCollection::Order::kCreation);

    // Observe only newly created tab models; metadata ticks do not tear down
    // native observers or thumbnail subscriptions.
    for (auto* model : tab_models_)
      if (!models.contains(model))
        model->RemoveObserver(this);
    for (auto* model : models)
      if (!tab_models_.contains(model))
        model->AddObserver(this);
    tab_models_ = std::move(models);

    for (auto it = cards_.begin(); it != cards_.end();) {
      if (!instance_indexes.contains(it->first)) {
        // Retain ownership until every raw_ptr referring to this card has
        // been released; a discarded temporary would delete it too early.
        auto removed = grid_->RemoveChildViewT(it->second.get());
        instances_.erase(it->first);
        it = cards_.erase(it);
        removed.reset();
      } else {
        ++it;
      }
    }
    const auto& current = content::panda::GetSpaceConfig(
        browser_view_->browser()->profile()->GetPath());
    size_t index = 0;
    for (const auto& instance : snapshot) {
      auto found = cards_.find(instance.id);
      InstanceCard* card = nullptr;
      if (found == cards_.end()) {
        card = grid_->AddChildView(std::make_unique<InstanceCard>(
            base::BindRepeating(&Overview::Select, weak_factory_.GetWeakPtr(),
                                instance.id),
            instance, instance.id == current.instance_id));
        cards_.emplace(instance.id, card);
      } else {
        card = found->second;
        card->Update(instance, instance.id == current.instance_id);
      }
      instances_[instance.id] = instance;
      if (grid_->GetIndexOf(card) != index)
        grid_->ReorderChildView(card, index);
      ++index;
    }
    if (create_card_ && grid_->GetIndexOf(create_card_) != index)
      grid_->ReorderChildView(create_card_, index);

    for (auto it = filter_buttons_.begin(); it != filter_buttons_.end();) {
      if (!it->first.empty() && !templates.contains(it->first)) {
        auto removed = filters_->RemoveChildViewT(it->second.get());
        it = filter_buttons_.erase(it);
        removed.reset();
      } else {
        ++it;
      }
    }
    size_t filter_index = 1;
    for (const auto& [id, info] : templates) {
      if (!filter_buttons_.contains(id))
        AddFilter(id);
      auto* button = filter_buttons_.at(id).get();
      if (filters_->GetIndexOf(button) != filter_index)
        filters_->ReorderChildView(button, filter_index);
      ++filter_index;
    }
    templates_ = std::move(templates);
    if (!selected_template_.empty() && !templates_.contains(selected_template_))
      selected_template_.clear();
    UpdateFilters();
    ApplyFilter();
  }
  void OnPaint(gfx::Canvas* canvas) override {
    gfx::ScopedCanvas scoped_canvas(canvas);
    const auto native_caption = NativeCaptionBounds();
    if (!native_caption.IsEmpty())
      canvas->sk_canvas()->clipRect(gfx::RectToSkRect(native_caption),
                                    SkClipOp::kDifference);
    cc::PaintFlags flags;
    const SkPoint points[] = {{0, 0}, {0, static_cast<SkScalar>(height())}};
    const SkColor4f colors[] = {
        SkColor4f::FromColor(PANDA_SPACE_HEADER_COLOR),
        SkColor4f::FromColor(SK_ColorWHITE),
        SkColor4f::FromColor(SkColorSetRGB(247, 248, 250))};
    const SkScalar positions[] = {0, .52f, 1};
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, positions, std::size(colors), SkTileMode::kClamp));
    canvas->DrawRect(GetLocalBounds(), flags);
    // Keep the complete title row identical to the native caption backdrop.
    canvas->FillRect(gfx::Rect(0, 0, width(), 52), PANDA_SPACE_HEADER_COLOR);
  }
  void Layout(PassKey) override {
    const int margin = width() >= 900 ? 44 : 24;
    title_->SetBounds(std::max(120, width() / 2 - 160), 0,
                      std::max(0, std::min(320, width() - 240)), 52);
    const auto native_caption = NativeCaptionBounds();
    const int return_x = !native_caption.IsEmpty() &&
                                 native_caption.CenterPoint().x() > width() / 2
                             ? native_caption.x() - 48
                             : width() - 52;
    return_->SetBounds(std::max(0, return_x), 10, 32, 32);
    rule_->SetBounds(0, 52, width(), 1);
    const bool compact = width() < 700;
    const int search_width = compact ? width() - 2 * margin : 272;
    const int filter_width = compact ? width() - 2 * margin
                                     : width() - 2 * margin - search_width - 24;
    filter_scroll_->SetBounds(margin, 82, std::max(0, filter_width), 36);
#if BUILDFLAG(IS_WIN)
    // A classic Windows ScrollView must receive a concrete content height;
    // its non-overlay scrollbar layout otherwise collapses the filter row.
    filters_->SetSize(gfx::Size(std::max(filter_width,
        filters_->GetPreferredSize().width()), 36));
#endif
    search_box_->SetBounds(compact ? margin : width() - margin - search_width,
                           compact ? 134 : 82, std::max(0, search_width), 36);
    search_icon_->SetBounds(13, 10, 16, 16);
    search_->SetBounds(40, 1, std::max(0, search_width - 52), 34);
    const int grid_y = compact ? 200 : 158;
    const int scroll_height = std::max(0, height() - grid_y - 96);
    // Bounded content layout measures each row at the actual viewport width.
    // A single tile therefore never inherits a stale full-window scroll size.
    scroll_->ClipHeightTo(0, scroll_height);
    scroll_->SetBounds(margin, grid_y, std::max(0, width() - 2 * margin),
                       scroll_height);
    empty_->SetBounds(margin, grid_y + 68, std::max(0, width() - 2 * margin),
                      24);
    const int footer_width = 244;
    footer_->SetBounds((width() - footer_width) / 2, std::max(0, height() - 72),
                       footer_width, 48);
    LayoutSuperclass<views::AccessiblePaneView>(this);
  }

  const raw_ptr<BrowserView> browser_view_;
  CreateInstanceCallback create_instance_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::View> rule_ = nullptr;
  raw_ptr<views::ImageButton> return_ = nullptr;
  raw_ptr<views::ScrollView> filter_scroll_ = nullptr;
  raw_ptr<views::BoxLayoutView> filters_ = nullptr;
  raw_ptr<views::View> search_box_ = nullptr;
  raw_ptr<views::ImageView> search_icon_ = nullptr;
  raw_ptr<views::Textfield> search_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<Grid> grid_ = nullptr;
  raw_ptr<CreateCard> create_card_ = nullptr;
  raw_ptr<views::Label> empty_ = nullptr;
  raw_ptr<ShortcutHud> footer_ = nullptr;
  std::map<std::string, raw_ptr<InstanceCard>> cards_;
  std::map<std::string, Instance> instances_;
  std::map<std::string, raw_ptr<TemplatePill>> filter_buttons_;
  std::map<std::string, std::pair<std::string, int>> templates_;
  std::string selected_template_;
  std::string search_text_;
  bool closing_ = false;
  bool refresh_pending_ = false;
  bool metadata_dirty_ = true;
  std::unique_ptr<views::ExternalFocusTracker> focus_tracker_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browser_observation_{this};
  std::set<TabStripModel*> tab_models_;
  base::WeakPtrFactory<Overview> weak_factory_{this};
};

BEGIN_METADATA(Overview)
END_METADATA

inline int NonClientHitTest(BrowserView* browser_view,
                            const gfx::Point& point) {
  auto it = OpenOverviews().find(browser_view);
  if (it == OpenOverviews().end() || !it->second || !it->second->GetVisible())
    return HTNOWHERE;
  gfx::Point point_in_view(point);
  if (browser_view->parent()) {
    views::View::ConvertPointToTarget(browser_view->parent(), it->second.get(),
                                      &point_in_view);
  }
  if (!browser_view->parent()) {
    views::View::ConvertPointToTarget(browser_view, it->second.get(),
                                      &point_in_view);
  }
  return it->second->HitTest(point_in_view);
}

}  // namespace panda_space_overview

inline bool PandaSpaceOverviewVisible(BrowserView* browser_view) {
  auto& open = panda_space_overview::OpenOverviews();
  auto it = open.find(browser_view);
  return it != open.end() && it->second && it->second->GetVisible();
}

inline void PandaRefreshSpaceOverview(BrowserView* browser_view) {
  auto& open = panda_space_overview::OpenOverviews();
  auto it = open.find(browser_view);
  if (it != open.end() && it->second) {
    it->second->RefreshMetadata();
  }
}

inline void PandaOpenSpaceOverview(
    BrowserView* browser_view,
    panda_space_overview::CreateInstanceCallback create_instance = {}) {
  auto& open = panda_space_overview::OpenOverviews();
  auto it = open.find(browser_view);
  if (it != open.end() && it->second) {
    it->second->Show(std::move(create_instance));
    return;
  }
  auto overview = std::make_unique<panda_space_overview::Overview>(
      browser_view, std::move(create_instance));
  auto* view = overview.get();
  open[browser_view] = view->GetWeakPtr();
  browser_view->AddChildView(std::move(overview));
  view->Show({});
}

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_OVERVIEW_H_
