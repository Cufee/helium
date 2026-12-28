// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_WORKSPACE_VIEWS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_WORKSPACE_VIEWS_H_

#include <memory>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_flat_edge_button.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/mojom/menu_source_type.mojom-forward.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/view.h"

class BrowserWindowInterface;

namespace views {
class MenuRunner;
}  // namespace views

namespace helium {

class WorkspaceController;

// The icon and name of the active workspace, shown above its tabs. Opens a
// bubble to edit them, and has a context menu to add a workspace.
class WorkspaceHeading : public TabStripFlatEdgeButton,
                         public views::ContextMenuController,
                         public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(WorkspaceHeading, TabStripFlatEdgeButton)

 public:
  explicit WorkspaceHeading(BrowserWindowInterface* browser);
  ~WorkspaceHeading() override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  void Update();
  void ShowEditor();

  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WorkspaceController> controller_;
  ui::SimpleMenuModel menu_model_{this};
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::CallbackListSubscription changed_subscription_;
};

// The row at the bottom of the sidebar with the icons of all workspaces.
class WorkspaceSwitcher : public views::View {
  METADATA_HEADER(WorkspaceSwitcher, views::View)

 public:
  WorkspaceSwitcher(BrowserWindowInterface* browser,
                    views::ContextMenuController& context_menu_controller);
  ~WorkspaceSwitcher() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;

 private:
  void Update();

  const raw_ref<WorkspaceController> controller_;
  const raw_ref<views::ContextMenuController> context_menu_controller_;
  std::vector<raw_ptr<TabStripFlatEdgeButton>> buttons_;
  base::CallbackListSubscription changed_subscription_;
};

}  // namespace helium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_WORKSPACE_VIEWS_H_
