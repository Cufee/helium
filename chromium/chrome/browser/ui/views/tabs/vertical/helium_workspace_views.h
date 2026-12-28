// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_WORKSPACE_VIEWS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_WORKSPACE_VIEWS_H_

#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_flat_edge_button.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

class BrowserWindowInterface;

namespace helium {

class WorkspaceController;

// The icon and name of the active workspace, shown above its tabs. Opens a
// bubble to edit them.
class WorkspaceHeading : public TabStripFlatEdgeButton {
  METADATA_HEADER(WorkspaceHeading, TabStripFlatEdgeButton)

 public:
  explicit WorkspaceHeading(BrowserWindowInterface* browser);
  ~WorkspaceHeading() override;

  void ShowEditor();

 private:
  void Update();

  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WorkspaceController> controller_;
  base::CallbackListSubscription changed_subscription_;
};

// The row at the bottom of the sidebar with the icons of all workspaces and a
// button that adds one.
class WorkspaceSwitcher : public views::View {
  METADATA_HEADER(WorkspaceSwitcher, views::View)

 public:
  WorkspaceSwitcher(BrowserWindowInterface* browser,
                    base::RepeatingClosure on_created);
  ~WorkspaceSwitcher() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;

 private:
  void Update();

  const raw_ref<WorkspaceController> controller_;
  std::vector<raw_ptr<TabStripFlatEdgeButton>> buttons_;
  raw_ptr<TabStripFlatEdgeButton> add_button_;
  base::CallbackListSubscription changed_subscription_;
};

}  // namespace helium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_WORKSPACE_VIEWS_H_
