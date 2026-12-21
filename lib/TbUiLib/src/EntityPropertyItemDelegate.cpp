/*
 Copyright (C) 2010 Kristian Duske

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

#include "ui/EntityPropertyItemDelegate.h"

#include <QApplication>
#include <QColorDialog>
#include <QCompleter>
#include <QDebug>
#include <QEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSortFilterProxyModel>
#include <QStyle>
#include <QTimer>

#include "ui/EntityPropertyModel.h"
#include "ui/EntityPropertyTable.h"

namespace tb::ui
{

EntityPropertyItemDelegate::EntityPropertyItemDelegate(
  EntityPropertyTable* table,
  const EntityPropertyModel* model,
  const QSortFilterProxyModel* proxyModel,
  QWidget* parent)
  : QStyledItemDelegate{parent}
  , m_table{table}
  , m_model{model}
  , m_proxyModel{proxyModel}
{
}

QWidget* EntityPropertyItemDelegate::createEditor(
  QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
  auto* editor = QStyledItemDelegate::createEditor(parent, option, index);
  if (auto* lineEdit = dynamic_cast<QLineEdit*>(editor))
  {
    setupCompletions(lineEdit, index);
  }
  return editor;
}

void EntityPropertyItemDelegate::setEditorData(
  QWidget* editor, const QModelIndex& index) const
{
  QStyledItemDelegate::setEditorData(editor, index);

  // show the completions immediately when the editor is opened if the editor's text is
  // empty
  if (auto* lineEdit = dynamic_cast<QLineEdit*>(editor))
  {
    // Delay to work around https://github.com/TrenchBroom/TrenchBroom/issues/3082
    // Briefly, when typing the first letter of the text you want to enter to open the
    // cell editor, when setEditorData() runs, the letter has not been inserted into the
    // QLineEdit yet. Opening the completion popup and then typing the letter causes the
    // editor to close, which is issue #3082 and quite annoying. Only happens on Linux.
    QTimer::singleShot(0, lineEdit, [lineEdit]() {
      const auto text = lineEdit->text();
      if (text.isEmpty())
      {
        if (auto* completer = lineEdit->completer())
        {
          completer->setCompletionPrefix("");
          completer->complete();
        }
      }
    });
  }
}

void EntityPropertyItemDelegate::setupCompletions(
  QLineEdit* lineEdit, const QModelIndex& index) const
{
  auto* completer = new QCompleter{getCompletions(index), lineEdit};
  completer->setCaseSensitivity(Qt::CaseInsensitive);
  completer->setModelSorting(QCompleter::CaseInsensitivelySortedModel);
  lineEdit->setCompleter(completer);

  connect(
    completer,
    QOverload<const QString&>::of(&QCompleter::activated),
    this,
    [&, lineEdit](const QString& value) {
      lineEdit->setText(value);
      m_table->finishEditing(lineEdit);
    });

  connect(lineEdit, &QLineEdit::returnPressed, this, [&, lineEdit, completer]() {
    if (completer->popup()->isVisible() && !completer->popup()->currentIndex().isValid())
    {
      m_table->finishEditing(lineEdit);
    }
  });
}

bool EntityPropertyItemDelegate::editorEvent(
  QEvent* event,
  QAbstractItemModel* model,
  const QStyleOptionViewItem& option,
  const QModelIndex& index)
{
  if (event->type() == QEvent::MouseButtonRelease)
  {
    auto* sourceModel = qobject_cast<EntityPropertyModel*>(m_proxyModel->sourceModel());
    const auto sourceIndex = m_proxyModel->mapToSource(index);

    if (
      const auto color =
        sourceModel ? sourceModel->propertyColor(sourceIndex) : std::nullopt)
    {
      auto styleOption = option;
      initStyleOption(&styleOption, index);

      const auto* style =
        styleOption.widget ? styleOption.widget->style() : QApplication::style();
      const auto swatch = style->subElementRect(
        QStyle::SE_ItemViewItemDecoration, &styleOption, styleOption.widget);

      if (swatch.contains(static_cast<QMouseEvent*>(event)->pos()))
      {
        const auto picked = QColorDialog::getColor(*color, m_table, tr("Select Color"));
        if (picked.isValid())
        {
          sourceModel->setPropertyColor(sourceIndex, picked);
        }
        return true;
      }
    }
  }

  return QStyledItemDelegate::editorEvent(event, model, option, index);
}

QStringList EntityPropertyItemDelegate::getCompletions(const QModelIndex& index) const
{
  auto completions = m_model->getCompletions(m_proxyModel->mapToSource(index));
  completions.sort(Qt::CaseInsensitive);
  return completions;
}

} // namespace tb::ui
