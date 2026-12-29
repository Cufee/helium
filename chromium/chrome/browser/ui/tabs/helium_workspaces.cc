// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/helium_workspaces.h"

#include <algorithm>
#include <memory>
#include <set>

#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/helium/helium_layout_state_controller.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_id.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

namespace helium {

namespace {

constexpr char kIdKey[] = "id";
constexpr char kNameKey[] = "name";
constexpr char kIconKey[] = "icon";

// Session extra data key.
constexpr char kSessionKey[] = "helium.workspace";

// Carries a restored tab's workspace until its controller is created.
class RestoredWorkspace
    : public content::WebContentsUserData<RestoredWorkspace> {
 public:
  ~RestoredWorkspace() override = default;

  const std::string& id() const { return id_; }

 private:
  friend class content::WebContentsUserData<RestoredWorkspace>;

  RestoredWorkspace(content::WebContents* contents, const std::string& id)
      : content::WebContentsUserData<RestoredWorkspace>(*contents), id_(id) {}

  const std::string id_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(RestoredWorkspace);

}  // namespace

base::span<const std::pair<std::string_view, const gfx::VectorIcon*>>
GetWorkspaceIcons() {
  static constexpr std::pair<std::string_view, const gfx::VectorIcon*>
      kIcons[] = {
          {"star", &vector_icons::kStarFilledIcon},
          {"home", &vector_icons::kHomeIcon},
          {"work", &vector_icons::kWorkIcon},
          {"code", &vector_icons::kCodeIcon},
          {"science", &vector_icons::kScienceIcon},
          {"book", &kMenuBookIcon},
          {"mail", &vector_icons::kMailIcon},
          {"chat", &vector_icons::kChatIcon},
          {"calendar", &vector_icons::kCalendarTodayIcon},
          {"photo", &vector_icons::kPhotoIcon},
          {"brush", &kBrushFilledIcon},
          {"music", &kQueueMusicIcon},
          {"game", &vector_icons::kVideogameAssetIcon},
          {"shopping", &vector_icons::kShoppingBagIcon},
          {"travel", &vector_icons::kFlightIcon},
          {"explore", &kTravelExploreIcon},
          {"rocket", &kRocketLaunchIcon},
          {"bolt", &kBoltIcon},
  };
  return kIcons;
}

const gfx::VectorIcon& GetWorkspaceIcon(std::string_view name) {
  const auto icons = GetWorkspaceIcons();
  const auto it = std::ranges::find(
      icons, name, &std::pair<std::string_view, const gfx::VectorIcon*>::first);
  return it == icons.end() ? *icons.front().second : *it->second;
}

DEFINE_USER_DATA(WorkspaceTabController);

WorkspaceTabController::WorkspaceTabController(tabs::TabInterface& tab)
    : tab_(tab),
      scoped_unowned_user_data_(tab.GetUnownedUserDataHost(), *this) {
  content::WebContents* const contents = tab.GetContents();
  if (const RestoredWorkspace* restored =
          RestoredWorkspace::FromWebContents(contents)) {
    workspace_id_ = restored->id();
    contents->RemoveUserData(RestoredWorkspace::UserDataKey());
  }

  tab_subscriptions_.push_back(tab.RegisterDidInsert(base::BindRepeating(
      &WorkspaceTabController::OnDidInsert, base::Unretained(this))));
  tab_subscriptions_.push_back(tab.RegisterGroupChanged(base::BindRepeating(
      &WorkspaceTabController::OnGroupChanged, base::Unretained(this))));
}

WorkspaceTabController::~WorkspaceTabController() = default;

// static
WorkspaceTabController* WorkspaceTabController::From(tabs::TabInterface* tab) {
  return tab ? Get(tab->GetUnownedUserDataHost()) : nullptr;
}

// static
const WorkspaceTabController* WorkspaceTabController::From(
    const tabs::TabInterface* tab) {
  return tab ? Get(tab->GetUnownedUserDataHost()) : nullptr;
}

// static
void WorkspaceTabController::StashRestoredState(
    content::WebContents* contents,
    const std::map<std::string, std::string>& extra_data) {
  if (const std::string* id = base::FindOrNull(extra_data, kSessionKey)) {
    RestoredWorkspace::CreateForWebContents(contents, *id);
  }
}

// static
std::map<std::string, std::string> WorkspaceTabController::GetSessionExtraData(
    content::WebContents* contents) {
  const WorkspaceTabController* const controller =
      From(tabs::TabInterface::MaybeGetFromContents(contents));
  if (!controller || controller->workspace_id_.empty()) {
    return {};
  }

  return {{kSessionKey, controller->workspace_id_}};
}

void WorkspaceTabController::SetWorkspaceId(const std::string& id) {
  if (workspace_id_ != id) {
    workspace_id_ = id;
    PersistSessionData();
  }
}

void WorkspaceTabController::OnDidInsert(tabs::TabInterface* tab) {
  // The tab may have moved to a different window.
  if (!workspace_id_.empty()) {
    PersistSessionData();
  }
}

void WorkspaceTabController::PersistSessionData() {
  content::WebContents* const contents = tab_->GetContents();
  SessionService* const session_service = SessionServiceFactory::GetForProfile(
      Profile::FromBrowserContext(contents->GetBrowserContext()));
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(contents);
  const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
  if (session_service && window_id.is_valid() && tab_id.is_valid()) {
    session_service->AddTabExtraData(window_id, tab_id, kSessionKey,
                                     workspace_id_);
  }
}

void WorkspaceTabController::OnGroupChanged(
    tabs::TabInterface* tab,
    std::optional<tab_groups::TabGroupId> group) {
  BrowserWindowInterface* const browser = tab->GetBrowserWindowInterface();
  if (!group || !browser) {
    return;
  }

  // Tabs can join a group of another workspace, but a group is only in one.
  const TabStripModel* const model = browser->GetTabStripModel();
  const gfx::Range tabs = model->group_model()->GetTabGroup(*group)->ListTabs();
  for (size_t i = tabs.start(); i < tabs.end(); ++i) {
    tabs::TabInterface* const other = model->GetTabAtIndex(i);
    const bool joined_with_tab =
        tab->IsSplit() && other->GetSplit() == tab->GetSplit();
    if (other != tab && !joined_with_tab) {
      SetWorkspaceId(From(other)->workspace_id());
      return;
    }
  }
}

DEFINE_USER_DATA(WorkspaceController);

WorkspaceController::WorkspaceController(BrowserWindowInterface& browser)
    : browser_(browser),
      scoped_unowned_user_data_(browser.GetUnownedUserDataHost(), *this) {
  pref_change_registrar_.Init(browser.GetProfile()->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kHeliumWorkspaces,
      base::BindRepeating(&WorkspaceController::OnPrefChanged,
                          base::Unretained(this)));
  OnPrefChanged();
  browser.GetTabStripModel()->AddObserver(this);
}

WorkspaceController::~WorkspaceController() = default;

// static
WorkspaceController* WorkspaceController::From(
    BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

// static
const WorkspaceController* WorkspaceController::From(
    const BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

bool WorkspaceController::IsEnabled() const {
  const auto* const layout = HeliumLayoutStateController::From(&*browser_);
  return layout && layout->IsVerticalLayout();
}

size_t WorkspaceController::active_index() const {
  const auto it = std::ranges::find(workspaces_, active_id_, &Workspace::id);
  return it == workspaces_.end() ? 0 : it - workspaces_.begin();
}

size_t WorkspaceController::GetIndexOf(const tabs::TabInterface* tab) const {
  const auto* const controller = WorkspaceTabController::From(tab);
  if (!controller || controller->workspace_id().empty()) {
    return active_index();
  }

  const auto it = std::ranges::find(workspaces_, controller->workspace_id(),
                                    &Workspace::id);
  return it == workspaces_.end() ? 0 : it - workspaces_.begin();
}

bool WorkspaceController::IsInActiveWorkspace(
    const tabs::TabInterface* tab) const {
  return !IsEnabled() || GetIndexOf(tab) == active_index();
}

void WorkspaceController::Activate(size_t index) {
  if (index == active_index()) {
    return;
  }

  active_id_ = workspaces_[index].id;
  on_changed_callbacks_.Notify();

  TabStripModel* const model = browser_->GetTabStripModel();
  tabs::TabInterface* last_used = nullptr;
  for (tabs::TabInterface* const tab : *model) {
    if (GetIndexOf(tab) == index && !tab->IsPinned() &&
        (!last_used ||
         tab->GetContents()->GetLastActiveTimeTicks() >
             last_used->GetContents()->GetLastActiveTimeTicks())) {
      last_used = tab;
    }
  }

  if (last_used) {
    model->ActivateTab(last_used);
  } else {
    chrome::AddTabAt(&*browser_, GURL(), /*index=*/-1, /*foreground=*/true);
  }
}

void WorkspaceController::Create() {
  std::vector<Workspace> workspaces = workspaces_;
  workspaces.emplace_back(
      base::Uuid::GenerateRandomV4().AsLowercaseString(),
      l10n_util::GetStringFUTF16(IDS_HELIUM_WORKSPACE_DEFAULT_NAME,
                                 base::NumberToString16(workspaces.size() + 1)),
      std::string(
          GetWorkspaceIcons()[workspaces.size() % GetWorkspaceIcons().size()]
              .first));
  Save(workspaces);
  Activate(workspaces_.size() - 1);
}

void WorkspaceController::Update(const Workspace& workspace) {
  std::vector<Workspace> workspaces = workspaces_;
  const auto it = std::ranges::find(workspaces, workspace.id, &Workspace::id);
  if (it != workspaces.end()) {
    *it = workspace;
    Save(workspaces);
  }
}

void WorkspaceController::Remove(const std::string& id) {
  std::vector<Workspace> workspaces = workspaces_;
  std::erase_if(workspaces, [&id](const Workspace& workspace) {
    return workspace.id == id;
  });
  Save(workspaces);
}

void WorkspaceController::MoveTabs(const std::vector<tabs::TabHandle>& handles,
                                   size_t index) {
  TabStripModel* const model = browser_->GetTabStripModel();
  std::set<tabs::TabInterface*> tabs;
  for (const tabs::TabHandle handle : handles) {
    tabs::TabInterface* const tab = handle.Get();
    if (!tab || tab->IsPinned() ||
        tab->GetBrowserWindowInterface() != &*browser_) {
      continue;
    }

    tabs.insert(tab);
    if (const auto split = tab->GetSplit()) {
      tabs.insert_range(model->GetSplitData(*split)->ListTabs());
    }
  }

  // Tabs leave their group unless all of it moves.
  std::vector<int> ungrouped;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* const tab = model->GetTabAtIndex(i);
    const auto group = tab->GetGroup();
    if (!group || !tabs.contains(tab)) {
      continue;
    }

    const gfx::Range range =
        model->group_model()->GetTabGroup(*group)->ListTabs();
    for (size_t other = range.start(); other < range.end(); ++other) {
      if (!tabs.contains(model->GetTabAtIndex(other))) {
        ungrouped.push_back(i);
        break;
      }
    }
  }
  model->RemoveFromGroup(ungrouped);

  for (tabs::TabInterface* const tab : tabs) {
    WorkspaceTabController::From(tab)->SetWorkspaceId(workspaces_[index].id);
  }

  ShowWorkspaceOf(model->GetActiveTab());
  on_changed_callbacks_.Notify();
}

base::CallbackListSubscription WorkspaceController::RegisterOnChanged(
    base::RepeatingClosure callback) {
  return on_changed_callbacks_.Add(std::move(callback));
}

void WorkspaceController::OnTabStripModelChanged(
    TabStripModel* model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (change.type() == TabStripModelChange::kInserted) {
    for (const auto& inserted : change.GetInsert()->contents) {
      UpdateWorkspaceOf(inserted.tab);
    }
  }

  if (selection.active_tab_changed() && selection.new_tab) {
    ShowWorkspaceOf(selection.new_tab);
  }
}

void WorkspaceController::OnTabPinnedStateChanged(tabs::TabInterface* tab,
                                                  int index) {
  UpdateWorkspaceOf(tab);
}

void WorkspaceController::TabGroupedStateChanged(
    TabStripModel* model,
    std::optional<tab_groups::TabGroupId> old_group,
    std::optional<tab_groups::TabGroupId> new_group,
    tabs::TabInterface* tab,
    int index) {
  // The active tab may have joined a group of another workspace.
  ShowWorkspaceOf(model->GetActiveTab());
}

void WorkspaceController::ShowWorkspaceOf(const tabs::TabInterface* tab) {
  if (tab && GetIndexOf(tab) != active_index()) {
    active_id_ = workspaces_[GetIndexOf(tab)].id;
    on_changed_callbacks_.Notify();
  }
}

void WorkspaceController::UpdateWorkspaceOf(tabs::TabInterface* tab) {
  auto* const controller = WorkspaceTabController::From(tab);
  if (tab->IsPinned()) {
    controller->SetWorkspaceId(std::string());
  } else if (controller->workspace_id().empty()) {
    controller->SetWorkspaceId(workspaces_[active_index()].id);
  }
}

void WorkspaceController::OnPrefChanged() {
  workspaces_.clear();
  for (const base::Value& value :
       pref_change_registrar_.prefs()->GetList(prefs::kHeliumWorkspaces)) {
    const base::DictValue* const dict = value.GetIfDict();
    const std::string* const id = dict ? dict->FindString(kIdKey) : nullptr;
    if (!id) {
      continue;
    }

    const std::string* const name = dict->FindString(kNameKey);
    const std::string* const icon = dict->FindString(kIconKey);
    workspaces_.emplace_back(
        *id,
        name && !name->empty()
            ? base::UTF8ToUTF16(*name)
            : l10n_util::GetStringUTF16(IDS_HELIUM_WORKSPACE_FIRST_NAME),
        icon ? *icon : std::string());
  }

  if (workspaces_.empty()) {
    workspaces_.emplace_back(
        "default", l10n_util::GetStringUTF16(IDS_HELIUM_WORKSPACE_FIRST_NAME));
  }

  on_changed_callbacks_.Notify();
}

void WorkspaceController::Save(const std::vector<Workspace>& workspaces) {
  base::ListValue list;
  for (const Workspace& workspace : workspaces) {
    list.Append(base::DictValue()
                    .Set(kIdKey, workspace.id)
                    .Set(kNameKey, base::UTF16ToUTF8(workspace.name))
                    .Set(kIconKey, workspace.icon));
  }
  browser_->GetProfile()->GetPrefs()->SetList(prefs::kHeliumWorkspaces,
                                              std::move(list));
}

bool IsInHiddenWorkspace(const tabs::TabInterface* tab) {
  const WorkspaceController* const controller =
      WorkspaceController::From(tab->GetBrowserWindowInterface());
  return controller && !controller->IsInActiveWorkspace(tab);
}

int SkipHiddenTabs(const TabStripModel& model, int index, int offset) {
  while (model.ContainsIndex(index) &&
         IsInHiddenWorkspace(model.GetTabAtIndex(index))) {
    index += offset;
  }
  return index;
}

}  // namespace helium
