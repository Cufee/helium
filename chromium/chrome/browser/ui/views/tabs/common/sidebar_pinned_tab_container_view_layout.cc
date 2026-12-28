// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <algorithm>

#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state.h"
#include "chrome/browser/ui/views/tabs/common/pinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/common/pinned_tab_container_view_vertical_layout.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_node.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_view.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

// Lays pins out as full-width rows, like the tabs below them.

PinnedTabContainerViewVerticalLayout::PinnedTabContainerViewVerticalLayout() =
    default;
PinnedTabContainerViewVerticalLayout::~PinnedTabContainerViewVerticalLayout() =
    default;

gfx::Size PinnedTabContainerViewVerticalLayout::GetMinimumSize(
    const views::View* host) const {
  if (!PinnedTabContainerView().collection_node_ ||
      PinnedTabContainerView().collection_node_->GetDirectChildren().empty()) {
    return gfx::Size();
  }

  const size_t num_children =
      PinnedTabContainerView().collection_node_->GetDirectChildren().size();
  // Half of the second pin shows that there are more to scroll to.
  const int min_height =
      base::ClampCeil(GetLayoutConstant(LayoutConstant::kVerticalTabHeight) *
                      std::min(1.5f, static_cast<float>(num_children))) +
      (num_children > 1 ? PinnedTabContainerView::kTabPadding : 0);
  return gfx::Size(GetLayoutConstant(LayoutConstant::kVerticalTabMinWidth),
                   min_height);
}

views::ProposedLayout
PinnedTabContainerViewVerticalLayout::CalculateProposedLayout(
    const views::SizeBounds& size_bounds) const {
  views::ProposedLayout layouts;
  if (!PinnedTabContainerView().collection_node_) {
    return layouts;
  }

  const int horizontal_padding =
      GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
  const bool is_expanded =
      PinnedTabContainerView().GetTabStripCollapseState() ==
      tabs::VerticalTabStripCollapseState::kExpanded;

  int width = 0;
  int height = 0;
  for (views::View* child :
       PinnedTabContainerView().collection_node_->GetDirectChildren()) {
    const auto drag_data =
        PinnedTabContainerView().GetVisualDataForDraggedView(*child);
    // Groups draw their line in the padding of a collapsed tab strip.
    const int x = views::IsViewClass<TabGroupView>(child) && !is_expanded
                      ? 0
                      : horizontal_padding;
    const views::SizeBound child_width =
        size_bounds.width() - (x + horizontal_padding);
    gfx::Rect bounds(
        gfx::Point(x, drag_data ? drag_data->offset.y() : height),
        child->GetPreferredSize(views::SizeBounds(child_width, {})));
    bounds.set_width(child_width.value_or(bounds.width()));
    layouts.child_layouts.emplace_back(child, true, bounds);
    height += bounds.height() + PinnedTabContainerView::kTabPadding;
    width = std::max(width, bounds.right());
  }

  layouts.host_size = gfx::Size(
      width, std::max(0, height - PinnedTabContainerView::kTabPadding));
  return layouts;
}
