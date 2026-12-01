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

#ifndef RECORDERSETTINGS_H
#define RECORDERSETTINGS_H

namespace RecorderSettings {

constexpr char kSettingsGroup[] = "Recorder";

// Folder the recordings are written to. Empty means RecorderUtils::DefaultDirectory().
constexpr char kDirectory[] = "directory";

// Turn recording on automatically at startup. Off by default, so nothing is written to disk unless asked for.
constexpr char kStartEnabled[] = "start_enabled";
constexpr bool kDefaultStartEnabled = false;

}  // namespace RecorderSettings

#endif  // RECORDERSETTINGS_H
