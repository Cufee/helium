// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_SIDEBAR_WORKSPACES_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_SIDEBAR_WORKSPACES_H_

#include <optional>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tab_groups/tab_group_id.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/scroll_view.h"

class BrowserWindowInterface;

class HeliumSidebarWorkspaces final : public views::ScrollView,
                                      public TabStripModelObserver {
  METADATA_HEADER(HeliumSidebarWorkspaces, views::ScrollView)

 public:
  explicit HeliumSidebarWorkspaces(BrowserWindowInterface* browser);
  ~HeliumSidebarWorkspaces() override;

  bool HasGroups() const { return !groups_.empty(); }
  void Cycle(bool forward);

 private:
  void Rebuild();
  void Select(std::optional<tab_groups::TabGroupId> group);
  void UpdateSelection();
  void OnTabGroupChanged(const TabGroupChange& change) override;
  void OnTabGroupFocusChanged(
      std::optional<tab_groups::TabGroupId> new_group,
      std::optional<tab_groups::TabGroupId> old_group) override;

  const raw_ptr<BrowserWindowInterface> browser_;
  std::vector<tab_groups::TabGroupId> groups_;
  base::WeakPtrFactory<HeliumSidebarWorkspaces> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_HELIUM_SIDEBAR_WORKSPACES_H_
