/*
 Copyright (C) 2023 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ui/DrawShapeToolExtensionPage.h"

#include <QHBoxLayout>
#include <QPushButton>

#include "mdl/Map.h"
#include "mdl/Selection.h"
#include "ui/BorderLine.h"
#include "ui/MapDocument.h"
#include "ui/ViewConstants.h"

namespace tb::ui
{
namespace
{

void insertDivider(QHBoxLayout& layout)
{
  layout.insertWidget(
    layout.count() - 1, new BorderLine{BorderLine::Direction::Vertical});
}

} // namespace

DrawShapeToolExtensionPage::DrawShapeToolExtensionPage(QWidget* parent)
  : QWidget{parent}
{
  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(QMargins{});
  layout->setSpacing(LayoutConstants::MediumHMargin);
  layout->addStretch(1);
  setLayout(layout);
}

void DrawShapeToolExtensionPage::addWidget(QWidget* widget)
{
  auto* boxLayout = qobject_cast<QHBoxLayout*>(layout());
  if (boxLayout->count() == 1)
  {
    insertDivider(*boxLayout);
  }
  boxLayout->insertWidget(boxLayout->count() - 1, widget, 0, Qt::AlignVCenter);
}

QPushButton* DrawShapeToolExtensionPage::addButton(
  MapDocument& document,
  const QString& text,
  std::function<bool(const mdl::Selection&)> isEnabled)
{
  auto* button = new QPushButton{text};
  button->setEnabled(false);
  addWidget(button);

  const auto enableButton =
    [&document, button, isEnabled = std::move(isEnabled)](const auto&...) {
      button->setEnabled(isEnabled(document.map().selection()));
    };

  m_notifierConnection += document.documentWasLoadedNotifier.connect(enableButton);
  m_notifierConnection += document.documentDidChangeNotifier.connect(enableButton);
  m_notifierConnection += document.selectionDidChangeNotifier.connect(enableButton);
  return button;
}

void DrawShapeToolExtensionPage::addApplyButton(MapDocument& document)
{
  if (auto* boxLayout = qobject_cast<QHBoxLayout*>(layout()); boxLayout->count() > 1)
  {
    insertDivider(*boxLayout);
  }

  auto* applyButton = addButton(
    document, tr("Apply"), [](const auto& selection) { return selection.hasNodes(); });
  connect(applyButton, &QPushButton::clicked, this, [&]() { applyParametersNotifier(); });
}

} // namespace tb::ui
