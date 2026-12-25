/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   opentx - https://github.com/opentx/opentx
 *   th9x - http://code.google.com/p/th9x
 *   er9x - http://code.google.com/p/er9x
 *   gruvin9x - http://code.google.com/p/gruvin9x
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

#include "radio_gps_tool.h"

#include <algorithm>

#include "button.h"
#include "choice.h"
#include "edgetx.h"
#include "fonts.h"

// Every supported URI is "<prefix>lat,lon"
static const char* const uriTypePrefixes[RadioGpsTool::URI_TYPE_COUNT] = {
    "geo:",                       // RFC 5870
    "geo:0,0?q=",                 // Android search form
    "https://www.google.com/maps/search/?api=1&query=",  // Maps URLs API
    "https://maps.apple.com/place?coordinate=",  // iOS 18.4+
    "cm://map?ll=",               // CoMaps
    "guru://show?place=",         // Guru Maps
};

class CenteredGpsUriChoice : public Choice
{
 public:
  using Choice::Choice;

  void checkEvents() override
  {
    Choice::checkEvents();
    centerContentsVertically();
  }

  void centerContentsVertically()
  {
    lv_obj_update_layout(lvobj);
    // ChoiceBase creates the existing dropdown arrow before its label.
    lv_obj_t* arrowObject = lv_obj_get_child(lvobj, 0);
    if (arrowObject) {
      lv_obj_update_layout(arrowObject);
      lv_obj_set_y(arrowObject,
                   (lv_obj_get_height(lvobj) - lv_obj_get_height(arrowObject)) / 2);
    }
    lv_obj_update_layout(label);
    lv_obj_set_y(label, (lv_obj_get_height(lvobj) - lv_obj_get_height(label)) / 2);
  }
};

static void addGpsQrCorner(Window* parent, coord_t x, coord_t y,
                           const lv_point_t* points, coord_t size)
{
  lv_obj_t* corner = lv_line_create(parent->getLvObj());
  lv_obj_set_pos(corner, x, y);
  lv_obj_set_size(corner, size, size);
  lv_obj_set_style_line_width(corner, 1, LV_PART_MAIN);
  lv_obj_set_style_line_color(corner, lv_color_white(), LV_PART_MAIN);
  lv_line_set_points(corner, points, 3);
  lv_obj_clear_flag(corner, LV_OBJ_FLAG_CLICKABLE);
}

uint8_t RadioGpsTool::uriType = RadioGpsTool::URI_GEO_RFC5870;

RadioGpsTool::RadioGpsTool() :
    Page(ICON_RADIO_TOOLS)
{
  init();
  buildHeader(header);
  buildBody(body);
}

void RadioGpsTool::buildHeader(Window* window)
{
  header->setTitle(STR_MENUTOOLS);
  header->setTitle2(STR_GPS_MODEL_LOCATOR);
}

void RadioGpsTool::buildBody(Window* window)
{
  window->padAll(PAD_ZERO);

  // Three bands, top to bottom: coordinates label, QR code, controls.
  // The QR code takes whatever is left between the other two (capped at
  // QR_SZ), so it can never overlap them whatever the screen size.
  coord_t labelY = PAD_LARGE;
  coord_t labelH = getFontHeight(FONT(L));
  coord_t bottomY = window->height() - EdgeTxStyles::UI_ELEMENT_HEIGHT - PAD_LARGE * 2;
  const coord_t bracketSize = PAD_LARGE;
  const coord_t bracketGap = PAD_SMALL;
  const coord_t bracketExtent = bracketGap + bracketSize;

  // Treat the QR and its brackets as one group. The QR's own area must reserve
  // the brackets' actual outward reach at both ends, so the full group stays
  // between the coordinate label and the fixed controls.
  const coord_t groupTop = labelY + labelH;
  const coord_t groupBottom = bottomY;
  const coord_t qrAreaY = groupTop + bracketExtent;
  const coord_t qrAreaH = groupBottom - bracketExtent - qrAreaY;
  coord_t qrSz = std::min({QR_SZ, qrAreaH,
                           (coord_t)(window->width() - PAD_LARGE * 2)});
  if (qrSz < 0) qrSz = 0;

  gpsLabel = new StaticText(window, {PAD_LARGE, labelY, LV_SIZE_CONTENT, 0}, "", COLOR_THEME_PRIMARY1_INDEX, FONT(L));
  const coord_t qrX = (window->width() - qrSz) / 2;
  const coord_t qrY = qrAreaY + (qrAreaH - qrSz) / 2;
  gpsQR = new QRCode(window, qrX, qrY, qrSz, "");

  static const lv_point_t topLeft[] = {{0, PAD_LARGE}, {0, 0}, {PAD_LARGE, 0}};
  static const lv_point_t topRight[] = {{0, 0}, {PAD_LARGE, 0}, {PAD_LARGE, PAD_LARGE}};
  static const lv_point_t bottomRight[] = {{PAD_LARGE, 0}, {PAD_LARGE, PAD_LARGE}, {0, PAD_LARGE}};
  static const lv_point_t bottomLeft[] = {{PAD_LARGE, PAD_LARGE}, {0, PAD_LARGE}, {0, 0}};
  addGpsQrCorner(window, qrX - bracketGap - bracketSize,
                 qrY - bracketGap - bracketSize, topLeft, bracketSize);
  addGpsQrCorner(window, qrX + qrSz + bracketGap,
                 qrY - bracketGap - bracketSize, topRight, bracketSize);
  addGpsQrCorner(window, qrX + qrSz + bracketGap,
                 qrY + qrSz + bracketGap, bottomRight, bracketSize);
  addGpsQrCorner(window, qrX - bracketGap - bracketSize,
                 qrY + qrSz + bracketGap, bottomLeft, bracketSize);

  auto* uriChoice = new CenteredGpsUriChoice(
      window, {PAD_LARGE, bottomY, CHOICE_W, 0},
      STR_GPS_URI_TYPES, 0, URI_TYPE_COUNT - 1,
      [=]() { return uriType; },
      [=](int value) {
        uriType = value;
        refresh();
      });
  uriChoice->centerContentsVertically();

  new TextButton(window,
                {window->width() - BTN_SZ - PAD_LARGE * 2, bottomY, BTN_SZ, 0},
                STR_REFRESH, [=]() {
                  refresh();
                  return 0;
                });
  refresh();
}

void RadioGpsTool::init()
{
  gpsSensorID = -1;
  for (int i = 0; i < MAX_TELEMETRY_SENSORS; i++) {
    if (isGPSSensor(i+1)) {
      gpsSensorID = i;
      return;
    }
  }
}

// Coordinates are micro-degrees; integer math keeps all 6 decimals
static void formatCoord(char* buf, size_t len, int32_t value)
{
  uint32_t v = (value < 0) ? -(uint32_t)value : (uint32_t)value;
  snprintf(buf, len, "%s%u.%06u", value < 0 ? "-" : "",
           (unsigned)(v / 1000000), (unsigned)(v % 1000000));
}

void RadioGpsTool::refresh()
{
  if (gpsSensorID >= 0) {
    TelemetryItem& gpsItem = telemetryItems[gpsSensorID];
    char lat[16], lon[16], gps_uri[96];
    formatCoord(lat, sizeof(lat), gpsItem.gps.latitude);
    formatCoord(lon, sizeof(lon), gpsItem.gps.longitude);
    if (uriType >= URI_TYPE_COUNT) uriType = URI_GEO_RFC5870;
    snprintf(gps_uri, sizeof(gps_uri), "%s%s,%s", uriTypePrefixes[uriType], lat, lon);
    gpsQR->setData(gps_uri);
    gpsQR->show();
    gpsLabel->setText(getGPSSensorValue(gpsItem, 0));
  } else {
    gpsQR->hide();
    gpsLabel->setText(STR_NODATA);
  }
}
