// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/vertical/helium_sidebar_workspaces.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/break_iterator.h"
#include "base/i18n/number_formatting.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/tabs/public/tab_group.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/layout/box_layout_view.h"

namespace {

constexpr int kButtonSize = 30;
constexpr int kCornerRadius = 8;

views::LabelButton* AddButton(views::View* row,
                              views::Button::PressedCallback callback,
                              const std::u16string& name,
                              const gfx::VectorIcon* icon) {
  auto* button = row->AddChildView(
      std::make_unique<views::LabelButton>(std::move(callback)));
  button->SetBorder(views::CreateEmptyBorder(0));
  button->SetPreferredSize(gfx::Size(kButtonSize, kButtonSize));
  button->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  views::InstallRoundRectHighlightPathGenerator(button, gfx::Insets(),
                                                kCornerRadius);
  if (icon) {
    button->SetImageModel(views::Button::STATE_NORMAL,
                          ui::ImageModel::FromVectorIcon(
                              *icon, kColorToolbarButtonIconInactive, 16));
  } else {
    // Keep a leading emoji, including its modifiers, as one icon.
    base::i18n::BreakIterator it(name,
                                 base::i18n::BreakIterator::BREAK_CHARACTER);
    button->SetText(it.Init() && it.Advance() ? it.GetString() : name);
    button->SetTextSubpixelRenderingEnabled(false);
  }
  button->SetTooltipText(name);
  button->GetViewAccessibility().SetName(name);
  return button;
}

}  // namespace

HeliumSidebarWorkspaces::HeliumSidebarWorkspaces(
    BrowserWindowInterface* browser)
    : browser_(browser) {
  SetBackgroundColor(std::nullopt);
  SetHorizontalScrollBarMode(ScrollBarMode::kHiddenButEnabled);
  SetVerticalScrollBarMode(ScrollBarMode::kDisabled);
  SetDrawOverflowIndicator(false);
  ClipHeightTo(kButtonSize + 6, kButtonSize + 6);
  auto* row = SetContents(std::make_unique<views::BoxLayoutView>());
  row->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kCenter);
  row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  row->SetBetweenChildSpacing(4);
  row->SetInsideBorderInsets(gfx::Insets::VH(3, 8));
  browser_->GetTabStripModel()->AddObserver(this);
  Rebuild();
}

HeliumSidebarWorkspaces::~HeliumSidebarWorkspaces() = default;

void HeliumSidebarWorkspaces::Rebuild() {
  auto* const model = browser_->GetTabStripModel();
  auto* const groups = model->group_model();
  groups_ = groups->ListTabGroups();
  std::erase_if(groups_, [groups](const auto& id) {
    const auto* group = groups->GetTabGroup(id);
    return group->is_ephemeral() || !group->tab_count();
  });
  std::ranges::sort(groups_, {}, [groups](const auto& id) {
    return groups->GetTabGroup(id)->ListTabs().start();
  });

  contents()->RemoveAllChildViews();
  AddButton(contents(),
            base::BindRepeating(&HeliumSidebarWorkspaces::Select,
                                base::Unretained(this), std::nullopt),
            l10n_util::GetStringUTF16(IDS_HELIUM_SIDEBAR_ALL_TABS),
            &kGridViewIcon);
  for (const auto& id : groups_) {
    const auto* data = groups->GetTabGroup(id)->visual_data();
    const auto number = base::FormatNumber(contents()->children().size());
    auto* button =
        AddButton(contents(),
                  base::BindRepeating(&HeliumSidebarWorkspaces::Select,
                                      base::Unretained(this), id),
                  data->title().empty() ? number : data->title(), nullptr);
    button->SetEnabledTextColors(GetTabGroupDialogColorId(data->color()));
  }
  AddButton(
      contents(),
      base::BindRepeating(
          [](BrowserWindowInterface* window) {
            auto* tabs = window->GetTabStripModel();
            tabs->ExitFocusMode();
            chrome::CreateNewTabGroup(window);
            if (auto group = tabs->GetTabGroupForTab(tabs->active_index())) {
              tabs->EnterFocusMode(*group);
            }
          },
          base::Unretained(browser_.get())),
      l10n_util::GetStringUTF16(IDS_HELIUM_SIDEBAR_NEW_WORKSPACE), &kAddIcon);
  UpdateSelection();
}

void HeliumSidebarWorkspaces::Select(
    std::optional<tab_groups::TabGroupId> group) {
  auto* const model = browser_->GetTabStripModel();
  if (!group) {
    model->ExitFocusMode();
  } else if (model->group_model()->ContainsTabGroup(*group)) {
    model->EnterFocusMode(*group);
  }
}

void HeliumSidebarWorkspaces::Cycle(bool forward) {
  const auto current = browser_->GetTabStripModel()->GetFocusedGroup();
  auto it = std::ranges::find(groups_, current);
  if (forward) {
    it = it == groups_.end() ? groups_.begin() : std::next(it);
  } else {
    it = it == groups_.begin() ? groups_.end() : std::prev(it);
  }
  Select(it == groups_.end() ? std::nullopt : std::make_optional(*it));
}

void HeliumSidebarWorkspaces::UpdateSelection() {
  const auto current = browser_->GetTabStripModel()->GetFocusedGroup();
  for (size_t i = 0; i <= groups_.size(); ++i) {
    const bool active = i == 0 ? !current : current == groups_[i - 1];
    auto* button = contents()->children()[i].get();
    button->GetViewAccessibility().SetCheckedState(
        active ? ax::mojom::CheckedState::kTrue
               : ax::mojom::CheckedState::kFalse);
    button->SetBackground(
        active ? views::CreateRoundedRectBackground(
                     kColorToolbarButtonBackgroundHighlightedDefault,
                     kCornerRadius)
               : nullptr);
    if (active) {
      button->ScrollViewToVisible();
    }
  }
}

void HeliumSidebarWorkspaces::OnTabGroupChanged(const TabGroupChange& change) {
  // The model sends kClosed before it removes the group from the registry.
  if (change.type != TabGroupChange::kEditorOpened &&
      !weak_factory_.HasWeakPtrs()) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&HeliumSidebarWorkspaces::Rebuild,
                                  weak_factory_.GetWeakPtr()));
  }
}

void HeliumSidebarWorkspaces::OnTabGroupFocusChanged(
    std::optional<tab_groups::TabGroupId> new_group,
    std::optional<tab_groups::TabGroupId> old_group) {
  UpdateSelection();
}

BEGIN_METADATA(HeliumSidebarWorkspaces)
END_METADATA
