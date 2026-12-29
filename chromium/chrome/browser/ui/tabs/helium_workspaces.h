// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_HELIUM_WORKSPACES_H_
#define CHROME_BROWSER_UI_TABS_HELIUM_WORKSPACES_H_

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class BrowserWindowInterface;
class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace tab_groups {
class TabGroupId;
}  // namespace tab_groups

// Workspaces divide the unpinned tabs of windows with vertical tabs. A profile
// has a list of them, and each window shows the tabs of one at a time.
namespace helium {

struct Workspace {
  std::string id;
  std::u16string name;
  std::string icon;
};

// The icons to choose from, by the name that's stored for them.
base::span<const std::pair<std::string_view, const gfx::VectorIcon*>>
GetWorkspaceIcons();

// Returns the first icon for unknown names.
const gfx::VectorIcon& GetWorkspaceIcon(std::string_view name);

// The workspace of a tab. Kept on the tab so it survives discards and moves
// between windows, and mirrored into session extra data.
class WorkspaceTabController {
 public:
  explicit WorkspaceTabController(tabs::TabInterface& tab);
  WorkspaceTabController(const WorkspaceTabController&) = delete;
  WorkspaceTabController& operator=(const WorkspaceTabController&) = delete;
  ~WorkspaceTabController();

  DECLARE_USER_DATA(WorkspaceTabController);

  static WorkspaceTabController* From(tabs::TabInterface* tab);
  static const WorkspaceTabController* From(const tabs::TabInterface* tab);

  // Holds the workspace from a restored tab's extra_data until the tab's
  // controller is created.
  static void StashRestoredState(
      content::WebContents* contents,
      const std::map<std::string, std::string>& extra_data);

  static std::map<std::string, std::string> GetSessionExtraData(
      content::WebContents* contents);

  // Empty for pinned tabs and until the tab is in a window.
  const std::string& workspace_id() const { return workspace_id_; }
  void SetWorkspaceId(const std::string& id);

 private:
  void OnDidInsert(tabs::TabInterface* tab);
  void OnGroupChanged(tabs::TabInterface* tab,
                      std::optional<tab_groups::TabGroupId> group);
  void PersistSessionData();

  const raw_ref<tabs::TabInterface> tab_;
  std::string workspace_id_;
  std::vector<base::CallbackListSubscription> tab_subscriptions_;
  ui::ScopedUnownedUserData<WorkspaceTabController> scoped_unowned_user_data_;
};

// The active workspace of a window.
class WorkspaceController : public TabStripModelObserver {
 public:
  explicit WorkspaceController(BrowserWindowInterface& browser);
  WorkspaceController(const WorkspaceController&) = delete;
  WorkspaceController& operator=(const WorkspaceController&) = delete;
  ~WorkspaceController() override;

  DECLARE_USER_DATA(WorkspaceController);

  // Null for incognito windows and those without a tab strip.
  static WorkspaceController* From(BrowserWindowInterface* browser);
  static const WorkspaceController* From(const BrowserWindowInterface* browser);

  // Whether the window shows one workspace at a time.
  bool IsEnabled() const;

  // There is always at least one workspace.
  const std::vector<Workspace>& workspaces() const { return workspaces_; }
  size_t active_index() const;

  // Pinned tabs are in every workspace.
  bool IsInActiveWorkspace(const tabs::TabInterface* tab) const;

  // Shows the workspace and its last used tab, or a new one if it's empty.
  void Activate(size_t index);

  // Adds a workspace at the end and shows it.
  void Create();

  // Both do nothing if another window removed the workspace.
  void Update(const Workspace& workspace);
  // Moves the workspace's tabs to the first one that's left.
  void Remove(const std::string& id);

  void MoveTabs(const std::vector<tabs::TabHandle>& tabs, size_t index);

  base::CallbackListSubscription RegisterOnChanged(
      base::RepeatingClosure callback);

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override;
  void TabGroupedStateChanged(TabStripModel* model,
                              std::optional<tab_groups::TabGroupId> old_group,
                              std::optional<tab_groups::TabGroupId> new_group,
                              tabs::TabInterface* tab,
                              int index) override;

 private:
  size_t GetIndexOf(const tabs::TabInterface* tab) const;
  void ShowWorkspaceOf(const tabs::TabInterface* tab);
  // Puts unpinned tabs that aren't in a workspace into the active one.
  void UpdateWorkspaceOf(tabs::TabInterface* tab);
  void OnPrefChanged();
  void Save(const std::vector<Workspace>& workspaces);

  const raw_ref<BrowserWindowInterface> browser_;
  std::vector<Workspace> workspaces_;
  std::string active_id_;
  PrefChangeRegistrar pref_change_registrar_;
  base::RepeatingClosureList on_changed_callbacks_;
  ui::ScopedUnownedUserData<WorkspaceController> scoped_unowned_user_data_;
};

// Returns whether the tab is hidden because its window shows another workspace.
bool IsInHiddenWorkspace(const tabs::TabInterface* tab);

// Returns the first index, from index on in steps of offset, that isn't of a
// tab in a hidden workspace. It may be out of bounds.
int SkipHiddenTabs(const TabStripModel& model, int index, int offset);

}  // namespace helium

#endif  // CHROME_BROWSER_UI_TABS_HELIUM_WORKSPACES_H_
