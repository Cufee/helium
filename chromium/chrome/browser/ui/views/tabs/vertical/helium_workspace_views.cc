// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/vertical/helium_workspace_views.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/helium_workspaces.h"
#include "chrome/grit/generated_resources.h"
#include "components/strings/grit/components_strings.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/models/dialog_model_host.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/layout/table_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/widget/widget.h"

namespace helium {

namespace {

constexpr int kIconSize = 16;
constexpr int kHeadingIconSpacing = 10;
constexpr float kInactiveIconOpacity = 0.5f;

constexpr int kSwitcherButtonSize = 28;
constexpr int kSwitcherButtonGap = 4;

constexpr size_t kPickerColumns = 6;
constexpr int kPickerButtonPadding = 8;
constexpr int kPickerButtonRadius = 8;

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kNameFieldId);
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kIconPickerId);

// A grid with all workspace icons, one of which is selected.
class IconPicker : public views::View {
  METADATA_HEADER(IconPicker, views::View)

 public:
  using SelectedCallback = base::RepeatingCallback<void(const std::string&)>;

  IconPicker(const gfx::VectorIcon& selected, SelectedCallback on_selected)
      : on_selected_(std::move(on_selected)) {
    auto* const layout =
        SetLayoutManager(std::make_unique<views::TableLayout>());
    for (size_t column = 0; column < kPickerColumns; ++column) {
      layout->AddColumn(views::LayoutAlignment::kCenter,
                        views::LayoutAlignment::kCenter, 1.0f,
                        views::TableLayout::ColumnSize::kUsePreferred, 0, 0);
    }

    const auto icons = GetWorkspaceIcons();
    layout->AddRows((icons.size() + kPickerColumns - 1) / kPickerColumns,
                    views::TableLayout::kFixedSize);
    for (size_t i = 0; i < icons.size(); ++i) {
      const auto& [name, icon] = icons[i];
      views::ImageButton* const button =
          AddChildView(views::CreateVectorImageButtonWithNativeTheme(
              base::BindRepeating(&IconPicker::OnPressed,
                                  base::Unretained(this), i),
              *icon, kIconSize));
      button->SetBorder(views::CreateEmptyBorder(kPickerButtonPadding));
      button->GetViewAccessibility().SetName(base::UTF8ToUTF16(name));
      views::InstallRoundRectHighlightPathGenerator(button, gfx::Insets(),
                                                    kPickerButtonRadius);
      if (icon == &selected) {
        Select(button);
      }
    }
  }

 private:
  void OnPressed(size_t index) {
    Select(children()[index]);
    on_selected_.Run(std::string(GetWorkspaceIcons()[index].first));
  }

  void Select(views::View* button) {
    for (views::View* const child : children()) {
      child->SetBackground(child == button ? views::CreateRoundedRectBackground(
                                                 ui::kColorSysTonalContainer,
                                                 kPickerButtonRadius)
                                           : nullptr);
    }
  }

  const SelectedCallback on_selected_;
};

BEGIN_METADATA(IconPicker)
END_METADATA

// Applies the changes once the bubble closes, however it does.
class EditorDelegate : public ui::DialogModelDelegate {
 public:
  EditorDelegate(BrowserWindowInterface& browser, const Workspace& workspace)
      : browser_(browser.GetWeakPtr()), workspace_(workspace) {}

  void SetIcon(const std::string& icon) { workspace_.icon = icon; }

  void Save() {
    if (WorkspaceController* const controller =
            WorkspaceController::From(browser_.get())) {
      workspace_.name =
          dialog_model()->GetTextfieldByUniqueId(kNameFieldId)->text();
      controller->Update(workspace_);
    }
  }

  void Remove(const ui::Event& event) {
    WorkspaceController::From(browser_.get())->Remove(workspace_.id);
    dialog_model()->host()->Close();
  }

 private:
  const base::WeakPtr<BrowserWindowInterface> browser_;
  Workspace workspace_;
};

void ConfigureButton(TabStripFlatEdgeButton* button) {
  button->SetIconSize(kIconSize);
  button->SetCornerRadius(
      GetLayoutConstant(LayoutConstant::kVerticalTabCornerRadius));
  button->SetPaintTransparent(true);

  // The ink drop needs a layer.
  button->SetPaintToLayer();
  button->layer()->SetFillsBoundsOpaquely(false);
}

}  // namespace

WorkspaceHeading::WorkspaceHeading(BrowserWindowInterface* browser)
    : browser_(*browser), controller_(*WorkspaceController::From(browser)) {
  ConfigureButton(this);
  SetCallback(base::BindRepeating(&WorkspaceHeading::ShowEditor,
                                  base::Unretained(this)));
  SetHorizontalAlignment(gfx::ALIGN_LEFT);

  // Align the icon with the tab favicons.
  const gfx::Insets insets = gfx::Insets::VH(
      0, GetLayoutConstant(LayoutConstant::kTabHorizontalPadding));
  SetLabelInsets(insets, insets);
  SetImageLabelSpacing(kHeadingIconSpacing);
  SetShouldShowLabel(true);
  SetForegroundColorId(kColorToolbarButtonIconDisabled);
  SetLabelStyle(views::style::STYLE_BODY_4_BOLD);
  SetPreferredSize(
      gfx::Size(-1, GetLayoutConstant(LayoutConstant::kVerticalTabHeight)));

  changed_subscription_ = controller_->RegisterOnChanged(
      base::BindRepeating(&WorkspaceHeading::Update, base::Unretained(this)));
  Update();
}

WorkspaceHeading::~WorkspaceHeading() = default;

void WorkspaceHeading::Update() {
  const Workspace& workspace =
      controller_->workspaces()[controller_->active_index()];
  SetLabelText(workspace.name);
  UpdateIcon(ui::ImageModel::FromVectorIcon(GetWorkspaceIcon(workspace.icon)));
  GetViewAccessibility().SetName(workspace.name);
}

void WorkspaceHeading::ShowEditor() {
  const Workspace& workspace =
      controller_->workspaces()[controller_->active_index()];

  auto delegate = std::make_unique<EditorDelegate>(*browser_, workspace);
  EditorDelegate* const delegate_ptr = delegate.get();
  ui::DialogModel::Builder builder(std::move(delegate));
  builder.SetAccessibleTitle(workspace.name)
      .OverrideShowCloseButton(false)
      .AddTextfield(kNameFieldId,
                    l10n_util::GetStringUTF16(IDS_HELIUM_WORKSPACE_NAME_LABEL),
                    workspace.name)
      .AddCustomField(
          std::make_unique<views::BubbleDialogModelHost::CustomView>(
              std::make_unique<IconPicker>(
                  GetWorkspaceIcon(workspace.icon),
                  base::BindRepeating(&EditorDelegate::SetIcon,
                                      base::Unretained(delegate_ptr))),
              views::BubbleDialogModelHost::FieldType::kControl),
          kIconPickerId)
      .AddOkButton(
          base::BindOnce(&EditorDelegate::Save, base::Unretained(delegate_ptr)),
          ui::DialogModel::Button::Params().SetLabel(
              l10n_util::GetStringUTF16(IDS_DONE)))
      .SetCloseActionCallback(
          base::BindOnce(&EditorDelegate::Save, base::Unretained(delegate_ptr)))
      .SetInitiallyFocusedField(kNameFieldId);
  if (controller_->workspaces().size() > 1) {
    builder.AddExtraButton(base::BindRepeating(&EditorDelegate::Remove,
                                               base::Unretained(delegate_ptr)),
                           ui::DialogModel::Button::Params().SetLabel(
                               l10n_util::GetStringUTF16(IDS_DELETE)));
  }

  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::make_unique<views::BubbleDialogModelHost>(
          builder.Build(), this, views::BubbleBorder::TOP_LEFT),
      views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
}

BEGIN_METADATA(WorkspaceHeading)
END_METADATA

WorkspaceSwitcher::WorkspaceSwitcher(BrowserWindowInterface* browser,
                                     base::RepeatingClosure on_created)
    : controller_(*WorkspaceController::From(browser)) {
  add_button_ = AddChildView(std::make_unique<TabStripFlatEdgeButton>());
  ConfigureButton(add_button_);
  add_button_->SetCallback(base::BindRepeating(&WorkspaceController::Create,
                                               base::Unretained(&*controller_))
                               .Then(std::move(on_created)));
  add_button_->UpdateIcon(ui::ImageModel::FromVectorIcon(kAddIcon));
  add_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_HELIUM_WORKSPACE_NEW));

  changed_subscription_ = controller_->RegisterOnChanged(
      base::BindRepeating(&WorkspaceSwitcher::Update, base::Unretained(this)));
  Update();
}

WorkspaceSwitcher::~WorkspaceSwitcher() = default;

gfx::Size WorkspaceSwitcher::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(kSwitcherButtonSize, kSwitcherButtonSize);
}

void WorkspaceSwitcher::Layout(PassKey) {
  gfx::Rect bounds = GetContentsBounds();
  const int add_button_x = bounds.right() - kSwitcherButtonSize;
  add_button_->SetBounds(add_button_x, bounds.y(), kSwitcherButtonSize,
                         kSwitcherButtonSize);

  // Center the icons in the row as long as they don't reach the add button, and
  // move them closer together once they do.
  const int count = buttons_.size();
  const int available = add_button_x - kSwitcherButtonGap - bounds.x();
  const int pitch = std::min(kSwitcherButtonSize + kSwitcherButtonGap,
                             (available + kSwitcherButtonGap) / count);
  const int width = count * pitch - kSwitcherButtonGap;
  int x =
      bounds.x() + std::min((bounds.width() - width) / 2, available - width);
  for (TabStripFlatEdgeButton* const button : buttons_) {
    button->SetBounds(x, bounds.y(), pitch - kSwitcherButtonGap,
                      kSwitcherButtonSize);
    x += pitch;
  }
}

void WorkspaceSwitcher::Update() {
  const std::vector<Workspace>& workspaces = controller_->workspaces();
  while (buttons_.size() > workspaces.size()) {
    TabStripFlatEdgeButton* const button = buttons_.back();
    buttons_.pop_back();
    RemoveChildViewT(button);
  }
  while (buttons_.size() < workspaces.size()) {
    auto* const button = AddChildViewAt(
        std::make_unique<TabStripFlatEdgeButton>(), buttons_.size());
    ConfigureButton(button);
    button->SetCallback(base::BindRepeating(&WorkspaceController::Activate,
                                            base::Unretained(&*controller_),
                                            buttons_.size()));
    buttons_.push_back(button);
  }

  for (size_t i = 0; i < workspaces.size(); ++i) {
    TabStripFlatEdgeButton* const button = buttons_[i];
    button->UpdateIcon(
        ui::ImageModel::FromVectorIcon(GetWorkspaceIcon(workspaces[i].icon)));
    button->SetIconOpacity(
        i == controller_->active_index() ? 1.0f : kInactiveIconOpacity);
    button->SetTooltipText(workspaces[i].name);
    button->GetViewAccessibility().SetName(workspaces[i].name);
  }

  InvalidateLayout();
}

BEGIN_METADATA(WorkspaceSwitcher)
END_METADATA

}  // namespace helium
