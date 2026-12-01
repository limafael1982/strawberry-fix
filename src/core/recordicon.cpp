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

#include <QIcon>
#include <QPixmap>
#include <QPainter>
#include <QPen>
#include <QColor>
#include <QRectF>

#include "recordicon.h"

QIcon RecordIcon() {

  QIcon icon;
  for (const int size : {16, 22, 32, 48}) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal margin = size * 0.15;
    p.setPen(QPen(QColor(120, 0, 0), qMax(1.0, size / 16.0)));
    p.setBrush(QColor(220, 30, 30));
    p.drawEllipse(QRectF(margin, margin, size - 2 * margin, size - 2 * margin));
    p.end();
    icon.addPixmap(pixmap);
  }

  return icon;

}
