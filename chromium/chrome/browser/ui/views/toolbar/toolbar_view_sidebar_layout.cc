// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <algorithm>
#include <optional>
#include <vector>

#include "base/containers/adapters.h"
#include "build/build_config.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/toolbar/browser_app_menu_button.h"
#include "chrome/browser/ui/views/toolbar/home_button.h"
#include "chrome/browser/ui/views/toolbar/reload_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view_class_properties.h"

namespace {

constexpr int kMargin = 8;
constexpr int kButtonGap = 2;
constexpr int kLocationBarTop = 45;
constexpr int kLocationBarHeight = 36;
constexpr int kExtensionsTop = kLocationBarTop + kLocationBarHeight + kMargin;
constexpr int kExtensionsRowHeight = 28;
constexpr int kMinExtensionTilesWidth = 64;

}  // namespace

void ToolbarView::SetSidebarCaptionInsets(const gfx::Insets& insets) {
  if (sidebar_caption_insets_ != insets) {
    sidebar_caption_insets_ = insets;
    InvalidateLayout();
  }
}

std::optional<views::ProposedLayout> ToolbarView::CalculateSidebarLayout(
    const views::SizeBounds& bounds) const {
  if (!browser_view_->IsToolbarInSidebar()) {
    return std::nullopt;
  }

  views::ProposedLayout layout;
  const auto place = [&layout](views::View* view, const gfx::Rect& bounds) {
    layout.child_layouts.push_back({.child_view = view,
                                    .visible = !bounds.IsEmpty(),
                                    .bounds = bounds,
                                    .available_size =
                                        views::SizeBounds(bounds.size())});
  };

  std::vector<views::View*> unplaced;
  for (views::View* const child : children()) {
    if (child->GetProperty(views::kViewIgnoredByLayoutKey)) {
      continue;
    }
    if (layout_manager_->CanBeVisible(child)) {
      unplaced.push_back(child);
    } else {
      place(child, gfx::Rect());
    }
  }

  // Without pinned extensions, the extensions button is next to the navigation
  // buttons.
  views::View* const extensions = extensions_container_;
  const bool has_tiles =
      std::ranges::contains(unplaced, extensions) &&
      extensions->GetPreferredSize().width() > GetToolbarButtonSize().width();

  gfx::Insets insets = gfx::Insets::VH(0, kMargin);
  insets.SetToMax(sidebar_caption_insets_);

  // Buttons for the first row, by priority.
  std::vector<views::View*> top_row = {vertical_tabs_collapse_button_, back_,
                                       forward_, reload_};
  const size_t required_count = top_row.size();
  if (!has_tiles) {
    top_row.push_back(extensions);
  }
  top_row.insert(top_row.end(), {app_menu_button_, home_});

  int top_row_width = insets.width() - kButtonGap;
  for (size_t i = 0; i < top_row.size(); ++i) {
    const auto it = std::ranges::find(unplaced, top_row[i]);
    if (it != unplaced.end()) {
      const int width =
          top_row_width + kButtonGap + top_row[i]->GetPreferredSize().width();
      if (i < required_count || width <= bounds.width()) {
        top_row_width = width;
        unplaced.erase(it);
        continue;
      }
    }
    top_row[i] = nullptr;
  }

  const int width =
      std::max(bounds.width().value_or(top_row_width), top_row_width);
  int x = insets.left();
  for (views::View* const view : std::initializer_list<views::View*>{
           vertical_tabs_collapse_button_, app_menu_button_}) {
    if (view && std::ranges::contains(top_row, view)) {
      const gfx::Size size = view->GetPreferredSize();
      place(view, {{x, (kSidebarTopRowHeight - size.height()) / 2}, size});
      x += size.width() + kButtonGap;
    }
  }
  x = width - insets.right();
  for (views::View* const view : std::initializer_list<views::View*>{
           reload_, forward_, back_, home_, extensions}) {
    if (view && std::ranges::contains(top_row, view)) {
      const gfx::Size size = view->GetPreferredSize();
      x -= size.width();
      place(view, {{x, (kSidebarTopRowHeight - size.height()) / 2}, size});
      x -= kButtonGap;
    }
  }

  if (std::erase(unplaced, location_bar_view_)) {
    place(location_bar_view_,
          {kMargin, kLocationBarTop, width - 2 * kMargin, kLocationBarHeight});
  }
  if (has_tiles) {
    std::erase(unplaced, extensions);
  }
#if BUILDFLAG(IS_MAC)
  // The menu bar has the commands of the app menu.
  if (std::erase(unplaced, app_menu_button_)) {
    place(app_menu_button_, gfx::Rect());
  }
#endif

  x = width - kMargin;
  int y = kExtensionsTop;
  int bottom = kLocationBarTop + kLocationBarHeight;
  for (views::View* const view : base::Reversed(unplaced)) {
    const gfx::Size size = view->GetPreferredSize();
    if (size.IsEmpty()) {
      place(view, gfx::Rect());
      continue;
    }
    if (x - size.width() < kMargin) {
      x = width - kMargin;
      y += kExtensionsRowHeight + kMargin;
    }
    x -= size.width();
    place(view, {{x, y + (kExtensionsRowHeight - size.height()) / 2}, size});
    x -= kButtonGap;
    bottom = y + kExtensionsRowHeight;
  }

  if (has_tiles) {
    // Tiles share the row with other buttons if there's enough space.
    int tiles_width = x - kMargin;
    if (tiles_width < kMinExtensionTilesWidth) {
      tiles_width = width - 2 * kMargin;
      y = bottom + kMargin;
    }
    const int height = extensions->GetHeightForWidth(tiles_width);
    place(extensions, {kMargin, y, tiles_width, height});
    bottom = y + height;
  }

  layout.host_size = gfx::Size(width, bottom + kMargin);
  return layout;
}
