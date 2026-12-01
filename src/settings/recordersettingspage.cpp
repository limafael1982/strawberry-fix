/*
 * Strawberry Music Player
 *
 * Strawberry is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Strawberry is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "config.h"

#include <QString>
#include <QDir>
#include <QFileDialog>
#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>

#include "core/settings.h"
#include "core/player.h"
#include "core/recordicon.h"
#include "engine/enginebase.h"
#include "engine/recorderutils.h"
#include "constants/recordersettings.h"
#include "settingspage.h"
#include "recordersettingspage.h"
#include "ui_recordersettingspage.h"

class SettingsDialog;

RecorderSettingsPage::RecorderSettingsPage(SettingsDialog *dialog, const SharedPtr<Player> player, QWidget *parent)
    : SettingsPage(dialog, parent),
      ui_(new Ui_RecorderSettingsPage),
      player_(player) {

  ui_->setupUi(this);
  setWindowIcon(RecordIcon());

  QObject::connect(ui_->button_browse, &QPushButton::clicked, this, &RecorderSettingsPage::ChooseDirectory);
  QObject::connect(ui_->button_default, &QPushButton::clicked, this, &RecorderSettingsPage::ResetDirectory);

}

RecorderSettingsPage::~RecorderSettingsPage() { delete ui_; }

bool RecorderSettingsPage::IsEnabled() const {
  return player_->engine() && player_->engine()->recording_supported();
}

void RecorderSettingsPage::Load() {

  Settings s;
  s.beginGroup(RecorderSettings::kSettingsGroup);
  QString directory = s.value(RecorderSettings::kDirectory).toString();
  ui_->checkbox_start_enabled->setChecked(s.value(RecorderSettings::kStartEnabled, RecorderSettings::kDefaultStartEnabled).toBool());
  s.endGroup();

  if (directory.isEmpty()) directory = RecorderUtils::DefaultDirectory();
  ui_->lineedit_directory->setText(QDir::toNativeSeparators(directory));

  // Recording itself is not a stored setting: it's off at every start unless "Start recording when Strawberry starts" is on, so show the current state.
  ui_->checkbox_enabled->setChecked(player_->engine()->recording_enabled());

  Init(ui_->layout_recordersettingspage->parentWidget());

}

void RecorderSettingsPage::Save() {

  QString directory = QDir::fromNativeSeparators(ui_->lineedit_directory->text().trimmed());
  if (directory == RecorderUtils::DefaultDirectory()) directory.clear();

  Settings s;
  s.beginGroup(RecorderSettings::kSettingsGroup);
  s.setValue(RecorderSettings::kDirectory, directory);
  s.setValue(RecorderSettings::kStartEnabled, ui_->checkbox_start_enabled->isChecked());
  s.endGroup();

  // A new folder takes effect with the next file; the one being written stays where it is.
  player_->engine()->SetRecordingDirectory(directory);
  player_->engine()->SetRecordingEnabled(ui_->checkbox_enabled->isChecked());

}

void RecorderSettingsPage::ChooseDirectory() {

  const QString directory = QFileDialog::getExistingDirectory(this, tr("Save recordings to"), QDir::fromNativeSeparators(ui_->lineedit_directory->text()));
  if (!directory.isEmpty()) {
    ui_->lineedit_directory->setText(QDir::toNativeSeparators(directory));
  }

}

void RecorderSettingsPage::ResetDirectory() {
  ui_->lineedit_directory->setText(QDir::toNativeSeparators(RecorderUtils::DefaultDirectory()));
}
