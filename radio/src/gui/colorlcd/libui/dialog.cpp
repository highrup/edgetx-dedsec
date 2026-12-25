/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   libopenui - https://github.com/opentx/libopenui
 *
 * License GPLv2: http://www.gnu.org/licenses/gpl-2.0.html
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "dialog.h"

#include "edgetx.h"
#include "etx_lv_theme.h"
#include "keyboard_base.h"
#include "mainwindow.h"
#include "progress.h"
#include "static.h"
#include "textedit.h"

//-----------------------------------------------------------------------------

class BaseDialogForm : public Window
{
 public:
  BaseDialogForm(Window* parent, lv_coord_t width, bool flexLayout) : Window(parent, rect_t{})
  {
    etx_scrollbar(lvobj);
    padAll(PAD_TINY);
    if (flexLayout)
      setFlexLayout(LV_FLEX_FLOW_COLUMN, PAD_ZERO, width, LV_SIZE_CONTENT);
  }

 protected:
};

BaseDialog::BaseDialog(const char* title, bool closeIfClickedOutside,
                       lv_coord_t width, lv_coord_t maxHeight,
                       bool flexLayout) :
    BaseDialog(title, closeIfClickedOutside, width, maxHeight, flexLayout, false)
{
}

BaseDialog::BaseDialog(const char* title,
                       bool closeIfClickedOutside, lv_coord_t width,
                       lv_coord_t maxHeight, bool flexLayout, bool dedsecWindowStyle) :
    ModalWindow(closeIfClickedOutside)
{
  auto content = new Window(this, rect_t{});
  content->setWindowFlag(OPAQUE);
  content->padAll(PAD_ZERO);
  content->setFlexLayout(LV_FLEX_FLOW_COLUMN, PAD_ZERO, width, LV_SIZE_CONTENT);
  etx_solid_bg(content->getLvObj(), COLOR_THEME_PRIMARY1_INDEX);
  if (dedsecWindowStyle) {
    // Center each child in the frame and leave a one-pixel border reveal.
    lv_obj_set_flex_align(content->getLvObj(), LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_border_side(content->getLvObj(), LV_BORDER_SIDE_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(content->getLvObj(), 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(content->getLvObj(), lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_radius(content->getLvObj(), 0, LV_PART_MAIN);
  }
  lv_obj_center(content->getLvObj());

  const lv_coord_t childWidth = dedsecWindowStyle ? width - 2 : width;
  header = new StaticText(content,
      {0, 0, dedsecWindowStyle ? childWidth : LV_PCT(100), 0},
      title ? title : "", COLOR_THEME_PRIMARY2_INDEX);
  etx_solid_bg(header->getLvObj(), COLOR_THEME_PRIMARY1_INDEX);
  header->padAll(PAD_SMALL);
  header->show(title != nullptr);
  if (dedsecWindowStyle) {
    etx_txt_color(header->getLvObj(), COLOR_WHITE_INDEX);
    lv_obj_set_style_border_side(header->getLvObj(), LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_width(header->getLvObj(), 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(header->getLvObj(), lv_color_white(), LV_PART_MAIN);
    auto closeMark = new StaticText(header,
        {0, 0, EdgeTxStyles::UI_ELEMENT_HEIGHT, 0}, "X", COLOR_WHITE_INDEX, RIGHT);
    lv_obj_align(closeMark->getLvObj(), LV_ALIGN_RIGHT_MID, -PAD_SMALL, 0);
  }

  form = new BaseDialogForm(content, childWidth, flexLayout);
  etx_solid_bg(form->getLvObj(), COLOR_THEME_PRIMARY1_INDEX);
  if (maxHeight != LV_SIZE_CONTENT)
    lv_obj_set_style_max_height(form->getLvObj(), maxHeight - EdgeTxStyles::UI_ELEMENT_HEIGHT, LV_PART_MAIN);
}

void BaseDialog::setTitle(const char* title)
{
  header->setText(title);
}

//-----------------------------------------------------------------------------

ProgressDialog::ProgressDialog(const char* title,
                               std::function<void()> onClose) :
    BaseDialog(title, false), onClose(std::move(onClose))
{
  progress = new Progress(form, rect_t{0, 0, LV_PCT(100), EdgeTxStyles::UI_ELEMENT_HEIGHT});
  updateProgress(0);
}

void ProgressDialog::setTitle(std::string title)
{
  header->setText(title);
  header->show();
}

void ProgressDialog::updateProgress(int percentage)
{
  progress->setValue(percentage);
  lv_refr_now(nullptr);
}

void ProgressDialog::closeDialog()
{
  closeWindow();
  onClose();
}

//-----------------------------------------------------------------------------

MessageDialog::MessageDialog(const char* title,
                             const char* message, const char* info,
                             LcdFlags messageFlags, LcdFlags infoFlags) :
    BaseDialog(title, true)
{
  messageWidget = new StaticText(form, {0, 0, LV_PCT(100), LV_SIZE_CONTENT},
                                 message, COLOR_THEME_PRIMARY1_INDEX, messageFlags);

  if (info) {
    infoWidget = new StaticText(form, {0, 0, LV_PCT(100), LV_SIZE_CONTENT},
                                info, COLOR_THEME_PRIMARY1_INDEX, infoFlags);
  }
}

void MessageDialog::onClicked() { closeWindow(); }

//-----------------------------------------------------------------------------

DynamicMessageDialog::DynamicMessageDialog(
    const char* title, std::function<std::string()> textHandler,
    const char* message, const int lineHeight, LcdColorIndex color, LcdFlags textFlags) :
    BaseDialog(title, true)
{
  messageWidget = new StaticText(form, {0, 0, LV_PCT(100), LV_SIZE_CONTENT},
                                 message, COLOR_THEME_PRIMARY1_INDEX, CENTERED);

  infoWidget = new DynamicText(form, {0, 0, LV_PCT(100), LV_SIZE_CONTENT},
                               textHandler, color, textFlags);
}

void DynamicMessageDialog::onClicked() { closeWindow(); }

//-----------------------------------------------------------------------------

ConfirmDialog::ConfirmDialog(const char* title,
                             const char* message,
                             std::function<void(void)> confirmHandler,
                             std::function<void(void)> cancelHandler) :
    BaseDialog(title, false, DIALOG_DEFAULT_WIDTH, DIALOG_DEFAULT_HEIGHT, true,
               true),
    confirmHandler(std::move(confirmHandler)),
    cancelHandler(std::move(cancelHandler))
{
  if (message) {
    new StaticText(form, {0, 0, LV_PCT(100), 0}, message,
                   COLOR_THEME_PRIMARY2_INDEX, CENTERED);
  }

  auto box = new Window(form, rect_t{});
  box->padAll(PAD_TINY);
  box->padTop(PAD_LARGE);
  box->setFlexLayout(LV_FLEX_FLOW_ROW, 40, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(box->getLvObj(), LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_SPACE_BETWEEN);

  new TextButton(box, rect_t{0, 0, 96, 0}, STR_NO, [=]() -> int8_t {
    onCancel();
    return 0;
  });

  new TextButton(box, rect_t{0, 0, 96, 0}, STR_YES, [=]() -> int8_t {
    this->closeWindow();
    this->confirmHandler();
    return 0;
  });
}

void ConfirmDialog::onCancel()
{
  closeWindow();
  if (cancelHandler) cancelHandler();
}

//-----------------------------------------------------------------------------

ChoiceDialog::ChoiceDialog(const char* title, const char* first,
                           const char* second,
                           bool firstEnabled, bool secondEnabled,
                           std::function<void(int)> choiceHandler,
                           std::function<void(ChoiceDialog*)> updateHandler) :
    BaseDialog(title, false, DIALOG_DEFAULT_WIDTH, DIALOG_DEFAULT_HEIGHT, true,
               true),
    choiceHandler(std::move(choiceHandler)),
    updateHandler(std::move(updateHandler))
{
  auto addChoiceButton = [this](const char* text, int choice) {
    auto button = new TextButton(
        form, {0, 0, LV_PCT(100), 0}, text, [this, choice]() -> uint8_t {
          this->closeWindow();
          if (this->choiceHandler) this->choiceHandler(choice);
          return 0;
        });
    // Choice rows sit inside the dialog frame; suppress the button's own
    // nested border while retaining its normal focus/highlight treatment.
    lv_obj_set_style_border_width(button->getLvObj(), 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(button->getLvObj(), 0,
                                  LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(button->getLvObj(), 0,
                                  LV_PART_MAIN | LV_STATE_PRESSED);
    return button;
  };

  auto addDisabledChoice = [this](const char* text, StaticText*& label) {
    auto docsRow = new Window(
        form, {0, 0, LV_PCT(100), EdgeTxStyles::UI_ELEMENT_HEIGHT});
    docsRow->setFlexLayout(LV_FLEX_FLOW_ROW, PAD_ZERO, LV_PCT(100),
                           EdgeTxStyles::UI_ELEMENT_HEIGHT);
    lv_obj_set_flex_align(docsRow->getLvObj(), LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label = new StaticText(docsRow, {0, 0, LV_PCT(100), LV_SIZE_CONTENT}, text,
                           COLOR_THEME_DISABLED_INDEX, CENTERED);
    return docsRow;
  };

  // Keep both representations in one list position so Lua can gate the first
  // choice while the native popup is already open. The disabled representation
  // remains the same black row with only its label using the disabled gray.
  firstButton = addChoiceButton(first, 1);
  firstDisabledRow = addDisabledChoice(first, firstDisabledText);
  this->firstEnabled = firstEnabled;
  firstButton->enable(firstEnabled);
  firstButton->show(firstEnabled);
  firstDisabledRow->show(!firstEnabled);

  if (secondEnabled) secondButton = addChoiceButton(second, 2);
  else {
    Window* disabledRow = addDisabledChoice(second, secondDisabledText);
    (void)disabledRow;
  }

  // The first button is created before its enabled state is known to LVGL's
  // focus group. If it is disabled, explicitly focus the first available row.
  if (!firstEnabled && secondButton)
    lv_group_focus_obj(secondButton->getLvObj());
}

void ChoiceDialog::checkEvents()
{
  Window::checkEvents();
  if (!deleted() && updateHandler) updateHandler(this);
}

void ChoiceDialog::updateChoices(const char* title, const char* first,
                                 const char* second)
{
  if (title) setTitle(title);
  if (first) {
    if (firstButton) firstButton->setText(first);
    else if (firstDisabledText) firstDisabledText->setText(first);
  }
  if (second) {
    if (secondButton) secondButton->setText(second);
    else if (secondDisabledText) secondDisabledText->setText(second);
  }
}

void ChoiceDialog::updateChoices(const char* title, const char* first,
                                 const char* second, bool enabled)
{
  updateChoices(title, first, second);
  if (firstEnabled == enabled) return;
  firstEnabled = enabled;
  if (firstButton) {
    firstButton->enable(enabled);
    firstButton->show(enabled);
  }
  if (firstDisabledRow) firstDisabledRow->show(!enabled);
}

void ChoiceDialog::onCancel()
{
  closeWindow();
  if (choiceHandler) choiceHandler(0);
}

//-----------------------------------------------------------------------------

LabelDialog::LabelDialog(const char *label, int length, const char* title,
            std::function<void(std::string)> _saveHandler,
            const char* excludedChars,
            std::function<void(void)> _cancelHandler) :
    ModalWindow(false), saveHandler(std::move(_saveHandler)),
    cancelHandler(std::move(_cancelHandler))
{
  strncpy(this->label, label, std::min(length, MAX_LABEL_LENGTH));
  this->label[length] = '\0';

  auto form = new Window(this, rect_t{});
  form->padAll(PAD_ZERO);
  form->setFlexLayout(LV_FLEX_FLOW_COLUMN, PAD_ZERO, LCD_W * 0.8,
                      LV_SIZE_CONTENT);
  etx_solid_bg(form->getLvObj());
  lv_obj_center(form->getLvObj());

  auto hdr = new StaticText(form, {0, 0, LV_PCT(100), 0}, title,
                            COLOR_WHITE_INDEX);
  etx_solid_bg(hdr->getLvObj(), COLOR_BLACK_INDEX);
  hdr->padAll(PAD_MEDIUM);

  // Visual close mark shared by every text-input popup.  Cancellation remains
  // handled by the existing CANCEL button / RTN key; this keeps the title-bar
  // mark consistent with the rest of the DedSec windows without adding another
  // focusable control.
  auto closeMark = new StaticText(hdr, {0, 0, EdgeTxStyles::UI_ELEMENT_HEIGHT, 0},
                                  "X", COLOR_WHITE_INDEX, RIGHT);
  lv_obj_align(closeMark->getLvObj(), LV_ALIGN_RIGHT_MID, -PAD_MEDIUM, 0);

  auto box = new Window(form, rect_t{});
  box->padAll(PAD_MEDIUM);
  box->setFlexLayout(LV_FLEX_FLOW_ROW, 40, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(box->getLvObj(), LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_SPACE_BETWEEN);

  auto edit = new TextEdit(box, rect_t{0, 0, LV_PCT(100), 0}, this->label, length);
  if (excludedChars)
    edit->setExcludedCharacters(excludedChars);

  box = new Window(form, rect_t{});
  box->padAll(PAD_MEDIUM);
  box->setFlexLayout(LV_FLEX_FLOW_ROW, 40, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(box->getLvObj(), LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_SPACE_BETWEEN);

  new TextButton(box, rect_t{0, 0, 96, 0}, STR_CANCEL, [=]() {
    closeWindow();
    return 0;
  });

  new TextButton(box, rect_t{0, 0, 96, 0}, STR_SAVE, [=]() {
    closeWindow();
    if (saveHandler != nullptr) saveHandler(this->label);
    return 0;
  });
}

void LabelDialog::onCancel()
{
  closeWindow();
  if (cancelHandler) cancelHandler();
}
