/*
 * Separate DedSec system-status and flight-log widgets.
 * License GPLv2.
 */

#include "widget.h"

#include <algorithm>
#include <math.h>

#include "edgetx.h"
#include "hal/adc_driver.h"
#include "hal/usb_driver.h"
#include "static.h"
#include "telemetry/telemetry.h"

#define ETX_STATE_DEDSEC_BG_FILL LV_STATE_USER_1

std::string getSensorCustomValue(uint8_t sensor, int32_t value,
                                 LcdFlags flags);

static bool sourceIsFresh(mixsrc_t source)
{
  if (source < MIXSRC_FIRST_TELEM || source > MIXSRC_LAST_TELEM) return false;
  TelemetryItem& item = telemetryItems[(source - MIXSRC_FIRST_TELEM) / 3];
  return item.isAvailable() && !item.isOld();
}

static TelemetryItem* gpsItemForSource(mixsrc_t source)
{
  if (source < MIXSRC_FIRST_TELEM || source > MIXSRC_LAST_TELEM)
    return nullptr;

  const uint8_t sensor = (source - MIXSRC_FIRST_TELEM) / 3;
  if (g_model.telemetrySensors[sensor].unit != UNIT_GPS) return nullptr;
  return &telemetryItems[sensor];
}

static bool gpsSourceHasFix(mixsrc_t source)
{
  TelemetryItem* item = gpsItemForSource(source);
  return TELEMETRY_STREAMING() && item && item->isAvailable() &&
         !item->isOld() &&
         (item->gps.latitude != 0 || item->gps.longitude != 0);
}


static void drawFilledPointer(lv_event_t* event)
{
  lv_draw_ctx_t* drawCtx = lv_event_get_draw_ctx(event);
  const auto* pointRight =
      static_cast<const bool*>(lv_event_get_user_data(event));
  if (!drawCtx || !pointRight) return;

  lv_obj_t* pointer = lv_event_get_target(event);
  lv_area_t area;
  lv_obj_get_coords(pointer, &area);
  const coord_t width = lv_obj_get_width(pointer);
  const coord_t height = lv_obj_get_height(pointer);
  if (width < 2 || height < 2) return;

  auto drawTriangle = [&](coord_t x, coord_t y, coord_t w, coord_t h,
                          lv_color_t color) {
    if (w < 2 || h < 2) return;
    lv_draw_rect_dsc_t fill;
    lv_draw_rect_dsc_init(&fill);
    fill.bg_color = color;
    fill.bg_opa = LV_OPA_COVER;
    fill.border_opa = LV_OPA_TRANSP;

    const coord_t halfHeight = std::max<coord_t>(1, (h - 1) / 2);
    for (coord_t row = 0; row < h; ++row) {
      const coord_t distanceFromTip = std::min(row, h - 1 - row);
      const coord_t extent = (w - 1) * distanceFromTip / halfHeight;
      const coord_t left = *pointRight ? 0 : w - 1 - extent;
      const coord_t right = *pointRight ? extent : w - 1;
      lv_area_t span = {area.x1 + x + left, area.y1 + y + row,
                        area.x1 + x + right, area.y1 + y + row};
      lv_draw_rect(drawCtx, &fill, &span);
    }
  };

  // Keep the 7x7 outer footprint, with a one-pixel black edge around the
  // narrower 5x5 white pointer (2px total reduction across each dimension).
  drawTriangle(0, 0, width, height, lv_color_black());
  drawTriangle(1, 1, width - 2, height - 2, lv_color_white());
}

static void drawFilledDownPointer(lv_event_t* event)
{
  lv_draw_ctx_t* drawCtx = lv_event_get_draw_ctx(event);
  if (!drawCtx) return;

  lv_obj_t* pointer = lv_event_get_target(event);
  lv_area_t area;
  lv_obj_get_coords(pointer, &area);
  const coord_t width = lv_obj_get_width(pointer);
  const coord_t height = lv_obj_get_height(pointer);
  if (width < 2 || height < 2) return;

  auto drawTriangle = [&](coord_t x, coord_t y, coord_t w, coord_t h,
                          lv_color_t color) {
    if (w < 2 || h < 2) return;
    lv_draw_rect_dsc_t fill;
    lv_draw_rect_dsc_init(&fill);
    fill.bg_color = color;
    fill.bg_opa = LV_OPA_COVER;
    fill.border_opa = LV_OPA_TRANSP;

    const coord_t center = (w - 1) / 2;
    for (coord_t row = 0; row < h; ++row) {
      const coord_t extent = (w - 1) * (h - 1 - row) / (h - 1);
      const coord_t left = center - extent / 2;
      const coord_t right = left + extent;
      lv_area_t span = {area.x1 + x + left, area.y1 + y + row,
                        area.x1 + x + right, area.y1 + y + row};
      lv_draw_rect(drawCtx, &fill, &span);
    }
  };

  drawTriangle(0, 0, width, height, lv_color_black());
  drawTriangle(1, 1, width - 2, height - 2, lv_color_white());
}

static void drawFilledLocationArrow(lv_event_t* event)
{
  lv_draw_ctx_t* drawCtx = lv_event_get_draw_ctx(event);
  if (!drawCtx) return;

  lv_obj_t* arrow = lv_event_get_target(event);
  lv_area_t area;
  lv_obj_get_coords(arrow, &area);
  const coord_t width = lv_obj_get_width(arrow);
  const coord_t height = lv_obj_get_height(arrow);
  if (width < 2 || height < 3) return;

  const auto* headingPtr =
      static_cast<const int32_t*>(lv_event_get_user_data(event));
  const int32_t heading = headingPtr ? *headingPtr : 0;
  constexpr float DEG_TO_RAD = 0.01745329251994329577f;
  const float radians = heading * DEG_TO_RAD;
  const float cosine = cosf(radians);
  const float sine = sinf(radians);
  const float centerX = (width - 1) / 2.0f;
  const float centerY = (height - 1) / 2.0f;

  lv_draw_rect_dsc_t fill;
  lv_draw_rect_dsc_init(&fill);
  fill.bg_color = lv_color_white();
  fill.bg_opa = LV_OPA_COVER;
  fill.border_opa = LV_OPA_TRANSP;

  auto insideArrow = [&](int32_t x, int32_t y) {
    if (x < 0 || y < 0 || x >= width || y >= height) return false;
    const coord_t center = width / 2;
    const coord_t notchY = height * 10 / 14;
    const coord_t outerLeft = center * (height - y) / height;
    const coord_t outerRight = center + (width - center) * y / height;
    if (y <= notchY || notchY >= height - 1)
      return x >= outerLeft && x <= outerRight;

    const coord_t innerLeft = center * (height - y) / (height - notchY);
    const coord_t innerRight =
        center + (width - center) * (y - notchY) / (height - notchY);
    return (x >= outerLeft && x <= innerLeft) ||
           (x >= innerRight && x <= outerRight);
  };

  // Rotate the arrow pixels in place. LVGL object transforms do not rotate
  // the rectangles emitted by this custom draw callback.
  for (coord_t y = 0; y < height; ++y) {
    coord_t spanStart = -1;
    for (coord_t x = 0; x < width; ++x) {
      const float dx = x - centerX;
      const float dy = y - centerY;
      const int32_t sourceX = lroundf(cosine * dx + sine * dy + centerX);
      const int32_t sourceY = lroundf(-sine * dx + cosine * dy + centerY);
      const bool filled = insideArrow(sourceX, sourceY);
      if (filled && spanStart < 0) spanStart = x;
      if ((!filled || x == width - 1) && spanStart >= 0) {
        const coord_t spanEnd = filled && x == width - 1 ? x : x - 1;
        lv_area_t row = {area.x1 + spanStart, area.y1 + y,
                         area.x1 + spanEnd, area.y1 + y};
        lv_draw_rect(drawCtx, &fill, &row);
        spanStart = -1;
      }
    }
  }
}

static std::string gpsCoordinateText(mixsrc_t source, bool latitude)
{
  TelemetryItem* item = gpsItemForSource(source);
  if (!item || !item->isAvailable()) return "--";

  return latitude ? getGPSCoord(item->gps.latitude, "NS", true)
                  : getGPSCoord(item->gps.longitude, "EW", true);
}

static std::string gpsCompactCoordinateText(mixsrc_t source, bool latitude)
{
  TelemetryItem* item = gpsItemForSource(source);
  if (!item || !item->isAvailable()) return "--";

  const int32_t coordinate =
      latitude ? item->gps.latitude : item->gps.longitude;
  const uint32_t magnitude = coordinate < 0
                                 ? (uint32_t)(-(int64_t)coordinate)
                                 : (uint32_t)coordinate;
  char text[20];
  const char direction = latitude ? (coordinate >= 0 ? 'N' : 'S')
                                  : (coordinate >= 0 ? 'E' : 'W');
  snprintf(text, sizeof(text), "%lu.%02lu°%c",
           (unsigned long)(magnitude / 1000000),
           (unsigned long)((magnitude % 1000000) / 10000), direction);
  return text;
}

static std::string sourceValueText(mixsrc_t source)
{
  if (source == MIXSRC_NONE) return "--";
  const int32_t value = getValue(source);
  if (source >= MIXSRC_FIRST_TELEM && source <= MIXSRC_LAST_TELEM) {
    return getSensorCustomValue((source - MIXSRC_FIRST_TELEM) / 3, value, 0);
  }
  return getSourceCustomValueString(source, value, 0);
}

static int32_t sourceDisplayValue(mixsrc_t source)
{
  if (source == MIXSRC_NONE) return 0;
  int32_t value = getValue(source);
  if (source >= MIXSRC_FIRST_TELEM && source <= MIXSRC_LAST_TELEM) {
    const uint8_t sensor = (source - MIXSRC_FIRST_TELEM) / 3;
    const auto& telemetrySensor = g_model.telemetrySensors[sensor];
    value = convertTelemetryValue(value, telemetrySensor.unit,
                                  telemetrySensor.prec, UNIT_DEGREE, 0);
  }
  return value;
}

static bool sourceIsLive(mixsrc_t source)
{
  if (source == MIXSRC_NONE) return false;
  if (source >= MIXSRC_FIRST_TELEM && source <= MIXSRC_LAST_TELEM)
    return TELEMETRY_STREAMING() && sourceIsFresh(source);
  return true;
}

class DedsecWindowWidget : public Widget
{
 public:
  DedsecWindowWidget(const WidgetFactory* factory, Window* parent,
                     const rect_t& rect, int screenNum, int zoneNum,
                     const char* title) :
      Widget(factory, parent, rect, screenNum, zoneNum), title(title)
  {
    padAll(PAD_ZERO);
    etx_obj_add_style(lvobj, styles->bg_opacity_transparent, LV_PART_MAIN);
    etx_obj_add_style(lvobj, styles->bg_opacity_cover,
                      LV_PART_MAIN | ETX_STATE_DEDSEC_BG_FILL);
    lv_obj_set_style_border_side(lvobj, LV_BORDER_SIDE_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(lvobj, 1, LV_PART_MAIN);
    delayLoad();
  }

  void delayedInit() override
  {
    titleBar = new Window(this, {0, 0, width(), TITLE_HEIGHT});
    titleBar->setWindowFlag(NO_FOCUS | NO_CLICK);
    lv_obj_set_style_bg_opa(titleBar->getLvObj(), LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_side(titleBar->getLvObj(), LV_BORDER_SIDE_BOTTOM,
                                 LV_PART_MAIN);
    lv_obj_set_style_border_width(titleBar->getLvObj(), 1, LV_PART_MAIN);

    titleLabel = new StaticText(
        titleBar,
        {PAD_SMALL, 0, width() - TITLE_HEIGHT - PAD_SMALL, TITLE_HEIGHT},
        title, COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    closeLabel = new StaticText(
        titleBar, {width() - TITLE_HEIGHT - 1, 0, TITLE_HEIGHT, TITLE_HEIGHT}, "X",
        COLOR_THEME_PRIMARY2_INDEX, FONT(XS) | CENTERED);

    buildBody();

    // Body graphics are created after the title bar.  Bring the opaque title
    // bar back to the foreground so animated lines cannot draw through it.
    lv_obj_move_foreground(titleBar->getLvObj());

    frame = new Window(this, {0, 0, width() - 1, height() - 1});
    frame->setWindowFlag(NO_FOCUS | NO_CLICK);
    etx_obj_add_style(frame->getLvObj(), styles->bg_opacity_transparent,
                      LV_PART_MAIN);
    lv_obj_set_style_border_side(frame->getLvObj(), LV_BORDER_SIDE_FULL,
                                 LV_PART_MAIN);
    lv_obj_set_style_border_width(frame->getLvObj(), 1, LV_PART_MAIN);

    update();
    foreground();
  }

  void update() override
  {
    if (!loaded || deleted()) return;

    auto widgetData = getPersistentData();
    textColor = widgetData->options[0].value.unsignedValue;
    backgroundColor = widgetData->options[1].value.unsignedValue;
    accentColor = widgetData->options[3].value.unsignedValue;

    etx_bg_color_from_flags(lvobj, backgroundColor);
    etx_bg_color_from_flags(titleBar->getLvObj(), backgroundColor);
    etx_txt_color_from_flags(titleLabel->getLvObj(), textColor);
    etx_txt_color_from_flags(closeLabel->getLvObj(), textColor);
    if (bodyLabel) etx_txt_color_from_flags(bodyLabel->getLvObj(), textColor);

    const lv_color_t accent = makeLvColor(colorToRGB(accentColor));
    lv_obj_set_style_border_color(lvobj, accent, LV_PART_MAIN);
    lv_obj_set_style_border_color(titleBar->getLvObj(), accent, LV_PART_MAIN);
    lv_obj_set_style_border_color(frame->getLvObj(), accent, LV_PART_MAIN);

    if (widgetData->options[2].value.boolValue)
      lv_obj_add_state(lvobj, ETX_STATE_DEDSEC_BG_FILL);
    else
      lv_obj_clear_state(lvobj, ETX_STATE_DEDSEC_BG_FILL);
  }

  static const WidgetOption commonOptions[];

 protected:
  virtual void buildBody() = 0;

  const char* title;
  LcdFlags textColor = 0;
  LcdFlags backgroundColor = 0;
  LcdFlags accentColor = 0;
  Window* titleBar = nullptr;
  StaticText* titleLabel = nullptr;
  StaticText* closeLabel = nullptr;
  StaticText* bodyLabel = nullptr;
  Window* frame = nullptr;

  static LAYOUT_VAL_SCALED(TITLE_HEIGHT, 18)
};

const WidgetOption DedsecWindowWidget::commonOptions[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {nullptr, WidgetOption::Bool}};

class SystemStatusWidget : public DedsecWindowWidget
{
 public:
  SystemStatusWidget(const WidgetFactory* factory, Window* parent,
                     const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "SYSTEM STATUS_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !armedLabel || !telemetryLabel ||
        !connectedLabel || !buzzerLabel || !gpsLabel)
      return;

    auto widgetData = getPersistentData();
    const mixsrc_t armSource =
        widgetData->options[4].value.unsignedValue;
    const mixsrc_t gpsSource =
        widgetData->options[5].value.unsignedValue;
    const mixsrc_t buzzerSource =
        widgetData->options[6].value.unsignedValue;
    const bool telemetry = TELEMETRY_STREAMING();
    const bool armed = armSource > MIXSRC_NONE && getValue(armSource) > 0;
    const bool gps = gpsSourceHasFix(gpsSource);
    const bool buzzer =
        buzzerSource > MIXSRC_NONE && getValue(buzzerSource) > 0;

    armedLabel->setText(armed ? "[ ARMED ]" : "  ARMED  ");
    telemetryLabel->setText(telemetry ? "[ TELEMETRY ]" : "  TELEMETRY  ");
    connectedLabel->setText(telemetry ? "[ CONNECTED ]" : "  CONNECTED  ");
    buzzerLabel->setText(buzzer ? "[ WARNING ]" : "  WARNING  ");
    gpsLabel->setText(gps ? "[ GPS ]" : "  GPS  ");
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (!loaded || deleted()) return;
    if (armedLabel) etx_txt_color_from_flags(armedLabel->getLvObj(), textColor);
    if (telemetryLabel)
      etx_txt_color_from_flags(telemetryLabel->getLvObj(), textColor);
    if (dronePrefix)
      etx_txt_color_from_flags(dronePrefix->getLvObj(), textColor);
    if (connectedLabel)
      etx_txt_color_from_flags(connectedLabel->getLvObj(), textColor);
    if (buzzerLabel)
      etx_txt_color_from_flags(buzzerLabel->getLvObj(), textColor);
    if (gpsLabel) etx_txt_color_from_flags(gpsLabel->getLvObj(), textColor);
  }

  static const WidgetOption options[];

 protected:
  void buildBody() override
  {
    const coord_t contentY = TITLE_HEIGHT + PAD_TINY;
    const coord_t statusX = width() * 2 / 5;
    const coord_t statusW = width() - statusX - PAD_SMALL;

    armedLabel = new StaticText(
        this, {statusX, contentY, statusW, STATUS_ROW_HEIGHT},
        "  ARMED  ", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    telemetryLabel = new StaticText(
        this, {statusX, contentY + STATUS_ROW_HEIGHT, statusW,
               STATUS_ROW_HEIGHT},
        "  TELEMETRY  ", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    dronePrefix = new StaticText(
        this, {PAD_SMALL, contentY + STATUS_ROW_HEIGHT * 2,
               statusX - PAD_SMALL, STATUS_ROW_HEIGHT},
        "DRONE ---", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    connectedLabel = new StaticText(
        this, {statusX, contentY + STATUS_ROW_HEIGHT * 2, statusW,
               STATUS_ROW_HEIGHT},
        "  CONNECTED  ", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    buzzerLabel = new StaticText(
        this, {statusX, contentY + STATUS_ROW_HEIGHT * 3, statusW,
               STATUS_ROW_HEIGHT},
        "  PINGING  ", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    gpsLabel = new StaticText(
        this, {statusX, contentY + STATUS_ROW_HEIGHT * 4, statusW,
               STATUS_ROW_HEIGHT},
        "  GPS  ", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
  }

  StaticText* dronePrefix = nullptr;
  StaticText* armedLabel = nullptr;
  StaticText* telemetryLabel = nullptr;
  StaticText* connectedLabel = nullptr;
  StaticText* buzzerLabel = nullptr;
  StaticText* gpsLabel = nullptr;

  static LAYOUT_VAL_SCALED(STATUS_ROW_HEIGHT, 14)
};

const WidgetOption SystemStatusWidget::options[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {"Arm source", WidgetOption::Source, MIXSRC_FIRST_SWITCH},
    {"GPS source", WidgetOption::Source, MIXSRC_NONE},
    {"Pinging source", WidgetOption::Source, MIXSRC_NONE},
    {nullptr, WidgetOption::Bool}};

class FlightLogWidget : public DedsecWindowWidget
{
 public:
  FlightLogWidget(const WidgetFactory* factory, Window* parent,
                  const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "FLIGHT TRACKING_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !bodyLabel) return;

    const bool recording =
        !usbPlugged() && isFunctionActive(FUNCTION_LOGS);
    const bool linked = TELEMETRY_STREAMING();
    const uint16_t minutes = sessionTimer / 60;
    const uint16_t seconds = sessionTimer % 60;
    char text[80];
    snprintf(text, sizeof(text),
             "SESSION: %02u:%02u\nLINK: %s\nREC: %s", minutes, seconds,
             linked ? "[ ONLINE ]" : "  OFFLINE  ",
             recording ? "> ACTIVE" : "> INACTIVE");
    bodyLabel->setText(text);
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (flightIcon) {
      lv_obj_set_style_img_recolor(
          flightIcon->getLvObj(), makeLvColor(colorToRGB(textColor)),
          LV_PART_MAIN);
      lv_obj_set_style_img_recolor_opa(flightIcon->getLvObj(), LV_OPA_COVER,
                                       LV_PART_MAIN);
    }
  }

 protected:
  void buildBody() override
  {
    bodyLabel = new StaticText(
        this, {PAD_SMALL, TITLE_HEIGHT + PAD_TINY, width() - 2 * PAD_SMALL,
               height() - TITLE_HEIGHT - PAD_TINY},
        "SESSION: 00:00\nLINK:   OFFLINE\nREC: > INACTIVE",
        COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    flightIcon =
        new StaticIcon(this, width() - 51, height() - 56,
                       ICON_FLIGHT_TRACKING, COLOR_THEME_PRIMARY2_INDEX);
  }

  StaticIcon* flightIcon = nullptr;
};

class GpsLocatorWidget : public DedsecWindowWidget
{
 public:
  GpsLocatorWidget(const WidgetFactory* factory, Window* parent,
                   const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "GPS LOCATOR_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !bodyLabel || !marker) return;

    auto widgetData = getPersistentData();
    const mixsrc_t latitude = widgetData->options[4].value.unsignedValue;
    const mixsrc_t longitude = widgetData->options[5].value.unsignedValue;
    const mixsrc_t satellites = widgetData->options[6].value.unsignedValue;
    const mixsrc_t distance = widgetData->options[7].value.unsignedValue;
    const mixsrc_t heading = widgetData->options[8].value.unsignedValue;
    const bool fix = gpsSourceHasFix(latitude) && gpsSourceHasFix(longitude);

    // The live locator must not present stale telemetry as current after link
    // loss.  Last Location owns the persistent cached-fix behavior.
    const std::string latText =
        fix ? gpsCompactCoordinateText(latitude, true) : "--";
    const std::string lonText =
        fix ? gpsCompactCoordinateText(longitude, false) : "--";
    const std::string satText =
        sourceIsLive(satellites) ? sourceValueText(satellites) : "--";
    const std::string distText =
        sourceIsLive(distance) ? sourceValueText(distance) : "--";
    const std::string headingText =
        sourceIsLive(heading) ? sourceValueText(heading) : "--";
    char text[160];
    static const char* scanningText[] = {
        "  SCANNING", "  SCANNING.", "  SCANNING..", "  SCANNING..."};
    const char* statusText =
        fix ? "  [ GPS FIX ]"
            : scanningText[(get_tmr10ms() / 100) % 4];
    snprintf(text, sizeof(text),
             "%s\n  LAT: %s\n  LON: %s\n  SAT: %s\n  DST: %s\n  HDG: %s",
             statusText, latText.c_str(),
             lonText.c_str(), satText.c_str(), distText.c_str(),
             headingText.c_str());
    bodyLabel->setText(text);

    const uint8_t phase = (get_tmr10ms() / 25) & 7;
    static const int8_t markerX[8] = {0, 6, 9, 6, 0, -6, -9, -6};
    static const int8_t markerY[8] = {-9, -6, 0, 6, 9, 6, 0, -6};
    lv_obj_set_pos(marker, radarSize / 2 + markerX[phase] - 4,
                   radarSize / 2 + markerY[phase] - 4);
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (!loaded || deleted()) return;
    if (radar) {
      lv_obj_set_style_border_color(
          radar, makeLvColor(colorToRGB(accentColor)), LV_PART_MAIN);
    }
    for (uint8_t i = 0; i < 4; ++i) {
      if (markerBrackets[i])
        etx_line_color_from_flags(
            markerBrackets[i], COLOR2FLAGS(COLOR_THEME_DISABLED_INDEX));
    }
    for (uint8_t i = 0; i < 4; ++i) {
      if (compassLabels[i])
        etx_txt_color_from_flags(compassLabels[i], accentColor);
    }
    if (markerDot) etx_bg_color_from_flags(markerDot, accentColor);
  }

  static const WidgetOption options[];

 protected:
  void buildBody() override
  {
    const coord_t availableH = height() - TITLE_HEIGHT - PAD_SMALL * 2;
    const coord_t availableW = width() * 2 / 5;
    radarSize = availableW < availableH ? availableW : availableH;
    if (radarSize < 24) radarSize = 24;

    radar = lv_obj_create(lvobj);
    lv_obj_set_pos(radar, PAD_SMALL + 1, TITLE_HEIGHT + PAD_SMALL + 2);
    lv_obj_set_size(radar, radarSize, radarSize);
    lv_obj_set_style_bg_opa(radar, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(radar, 1, LV_PART_MAIN);
    lv_obj_clear_flag(radar, LV_OBJ_FLAG_CLICKABLE);

    marker = lv_obj_create(radar);
    lv_obj_set_size(marker, 9, 9);
    lv_obj_set_style_bg_opa(marker, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(marker, 0, LV_PART_MAIN);
    lv_obj_clear_flag(marker, LV_OBJ_FLAG_CLICKABLE);

    markerDot = lv_obj_create(marker);
    lv_obj_set_pos(markerDot, 3, 3);
    lv_obj_set_size(markerDot, 3, 3);
    lv_obj_set_style_bg_opa(markerDot, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(markerDot, 0, LV_PART_MAIN);
    lv_obj_clear_flag(markerDot, LV_OBJ_FLAG_CLICKABLE);

    markerBracketPoints[0][0] = {0, 2};
    markerBracketPoints[0][1] = {0, 0};
    markerBracketPoints[0][2] = {2, 0};
    markerBracketPoints[1][0] = {6, 0};
    markerBracketPoints[1][1] = {8, 0};
    markerBracketPoints[1][2] = {8, 2};
    markerBracketPoints[2][0] = {8, 6};
    markerBracketPoints[2][1] = {8, 8};
    markerBracketPoints[2][2] = {6, 8};
    markerBracketPoints[3][0] = {2, 8};
    markerBracketPoints[3][1] = {0, 8};
    markerBracketPoints[3][2] = {0, 6};
    for (uint8_t i = 0; i < 4; ++i) {
      markerBrackets[i] = lv_line_create(marker);
      lv_obj_set_style_line_width(markerBrackets[i], 1, LV_PART_MAIN);
      lv_line_set_points(markerBrackets[i], markerBracketPoints[i], 3);
    }

    static const char* compassText[] = {"N", "E", "S", "W"};
    for (uint8_t i = 0; i < 4; ++i) {
      compassLabels[i] = etx_label_create(radar, FONT_XXS_INDEX);
      lv_label_set_text(compassLabels[i], compassText[i]);
      lv_obj_update_layout(compassLabels[i]);
    }
    lv_obj_set_pos(compassLabels[0],
                   (radarSize - lv_obj_get_width(compassLabels[0])) / 2, 1);
    lv_obj_set_pos(compassLabels[1],
                   radarSize - lv_obj_get_width(compassLabels[1]) - 2,
                   (radarSize - lv_obj_get_height(compassLabels[1])) / 2);
    lv_obj_set_pos(compassLabels[2],
                   (radarSize - lv_obj_get_width(compassLabels[2])) / 2,
                   radarSize - lv_obj_get_height(compassLabels[2]) - 1);
    lv_obj_set_pos(compassLabels[3], 2,
                   (radarSize - lv_obj_get_height(compassLabels[3])) / 2);

    const coord_t dataX = PAD_SMALL * 2 + radarSize - 3;
    bodyLabel = new StaticText(
        this, {dataX, TITLE_HEIGHT + PAD_TINY, width() - dataX - PAD_SMALL,
               height() - TITLE_HEIGHT - PAD_TINY},
        "  SCANNING\n  LAT: --\n  LON: --\n  SAT: --\n  DST: --\n  HDG: --",
        COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
  }

  coord_t radarSize = 0;
  lv_obj_t* radar = nullptr;
  lv_obj_t* marker = nullptr;
  lv_obj_t* markerDot = nullptr;
  lv_obj_t* markerBrackets[4] = {};
  lv_obj_t* compassLabels[4] = {};
  lv_point_t markerBracketPoints[4][3];
};

const WidgetOption GpsLocatorWidget::options[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {"Latitude", WidgetOption::Source, MIXSRC_NONE},
    {"Longitude", WidgetOption::Source, MIXSRC_NONE},
    {"Satellites", WidgetOption::Source, MIXSRC_NONE},
    {"Distance", WidgetOption::Source, MIXSRC_NONE},
    {"Heading", WidgetOption::Source, MIXSRC_NONE},
    {nullptr, WidgetOption::Bool}};

class LastLocationWidget : public DedsecWindowWidget
{
 public:
  LastLocationWidget(const WidgetFactory* factory, Window* parent,
                     const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "LAST LOCATION_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !bodyLabel) return;

    auto widgetData = getPersistentData();
    const mixsrc_t latitude = widgetData->options[4].value.unsignedValue;
    const mixsrc_t longitude = widgetData->options[5].value.unsignedValue;
    captureLastFix();

    uint32_t age = hasFix ? (get_tmr10ms() - lastFixTime) / 100 : 0;
    const uint32_t minutes = age / 60;
    const uint32_t seconds = age % 60;
    char text[160];
    snprintf(text, sizeof(text), "LAT: %s\nLON: %s\nAGE: %02lu:%02lu",
             hasFix ? lastLatitude.c_str() : "--",
             hasFix ? lastLongitude.c_str() : "--",
             (unsigned long)minutes, (unsigned long)seconds);
    bodyLabel->setText(text);
    if (locationArrow) {
      if (hasFix) {
        const coord_t textBottom =
            TITLE_HEIGHT + PAD_TINY + getFontHeight(FONT(XS)) * 3;
        const coord_t arrowTop = textBottom + PAD_TINY;
        const coord_t bottomLimit = height() - PAD_SMALL - 1;
        const coord_t arrowHeight =
            std::min<coord_t>(14, bottomLimit - arrowTop);
        if (arrowHeight >= 4) {
          const coord_t arrowY =
              arrowTop + (bottomLimit - arrowTop - arrowHeight) / 2;
          lv_obj_set_pos(locationArrow, PAD_SMALL + 4, arrowY);
          lv_obj_set_size(locationArrow, 13, arrowHeight + 1);
          lv_obj_clear_flag(locationArrow, LV_OBJ_FLAG_HIDDEN);
          lv_obj_move_foreground(locationArrow);
        } else {
          lv_obj_add_flag(locationArrow, LV_OBJ_FLAG_HIDDEN);
        }
      } else {
        lv_obj_add_flag(locationArrow, LV_OBJ_FLAG_HIDDEN);
      }
    }
  }

  void background() override { captureLastFix(); }

  void captureLastFix()
  {
    if (!loaded || deleted()) return;
    auto widgetData = getPersistentData();
    const mixsrc_t latitude = widgetData->options[4].value.unsignedValue;
    const mixsrc_t longitude = widgetData->options[5].value.unsignedValue;
    const mixsrc_t heading = widgetData->options[6].value.unsignedValue;
    if (gpsSourceHasFix(latitude) && gpsSourceHasFix(longitude)) {
      lastLatitude = gpsCoordinateText(latitude, true);
      lastLongitude = gpsCoordinateText(longitude, false);
      if (sourceIsLive(heading)) {
        lastHeadingDegrees = sourceDisplayValue(heading) % 360;
        if (lastHeadingDegrees < 0) lastHeadingDegrees += 360;
      }
      lastFixTime = get_tmr10ms();
      hasFix = true;
    }
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (trackingIcon) {
      lv_obj_set_style_img_recolor(
          trackingIcon->getLvObj(), makeLvColor(colorToRGB(textColor)),
          LV_PART_MAIN);
      lv_obj_set_style_img_recolor_opa(trackingIcon->getLvObj(), LV_OPA_COVER,
                                       LV_PART_MAIN);
    }
    if (locationArrow) lv_obj_invalidate(locationArrow);
  }

  static const WidgetOption options[];

 protected:
  void buildBody() override
  {
    bodyLabel = new StaticText(
        this, {PAD_SMALL, TITLE_HEIGHT + PAD_TINY, width() - 2 * PAD_SMALL,
               height() - TITLE_HEIGHT - PAD_TINY},
        "LAT: --\nLON: --\nAGE: 00:00", COLOR_THEME_PRIMARY2_INDEX,
        FONT(XS));
    trackingIcon =
        new StaticIcon(this, width() - 51, height() - 52, ICON_TRACKING,
                       COLOR_THEME_PRIMARY2_INDEX);

    locationArrow = lv_obj_create(lvobj);
    lv_obj_set_size(locationArrow, 13, 15);
    lv_obj_set_style_bg_opa(locationArrow, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(locationArrow, 0, LV_PART_MAIN);
    lv_obj_clear_flag(locationArrow, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(locationArrow, drawFilledLocationArrow,
                        LV_EVENT_DRAW_POST, &lastHeadingDegrees);
    lv_obj_add_flag(locationArrow, LV_OBJ_FLAG_HIDDEN);
  }

  bool hasFix = false;
  int32_t lastHeadingDegrees = 0;
  tmr10ms_t lastFixTime = 0;
  std::string lastLatitude;
  std::string lastLongitude;
  StaticIcon* trackingIcon = nullptr;
  lv_obj_t* locationArrow = nullptr;
};

const WidgetOption LastLocationWidget::options[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {"Latitude", WidgetOption::Source, MIXSRC_NONE},
    {"Longitude", WidgetOption::Source, MIXSRC_NONE},
    {"Heading", WidgetOption::Source, MIXSRC_NONE},
    {nullptr, WidgetOption::Bool}};

class AttitudeWidget : public DedsecWindowWidget
{
 public:
  AttitudeWidget(const WidgetFactory* factory, Window* parent,
                 const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "DIGITAL FPV ATTITUDE_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !horizon) return;

    // Brief alternating laugh, followed by a long rest. setIcon() only
    // updates the canvas when the state changes, so this remains inexpensive.
    const uint32_t laughTime = get_tmr10ms();
    const uint32_t laughCycle = laughTime / 200;
    const uint32_t laughPhase = laughTime % 200;
    const bool animateSwap = laughPhase < 15 ||
                             (laughPhase >= 30 && laughPhase < 45);
    // Alternate the resting pose after every laugh cycle instead of always
    // resetting the left skull to open during the pause.
    const bool leftClosed = ((laughCycle & 1) != 0) != animateSwap;
    if (leftSkull && rightSkull) {
      leftSkull->setIcon(leftClosed ? ICON_SKULL_CLOSE : ICON_SKULL_OPEN);
      rightSkull->setIcon(leftClosed ? ICON_SKULL_OPEN : ICON_SKULL_CLOSE);
    }

    auto widgetData = getPersistentData();
    const mixsrc_t rollSource = widgetData->options[4].value.unsignedValue;
    const mixsrc_t pitchSource = widgetData->options[5].value.unsignedValue;
    const mixsrc_t telemetrySource =
        widgetData->options[6].value.unsignedValue;
    const bool attitudeAvailable =
        sourceIsLive(rollSource) && sourceIsLive(pitchSource);
    const bool liveFeed =
        TELEMETRY_STREAMING() && sourceIsFresh(telemetrySource);
    const bool rollTelemetry = rollSource >= MIXSRC_FIRST_TELEM &&
                               rollSource <= MIXSRC_LAST_TELEM;
    const bool pitchTelemetry = pitchSource >= MIXSRC_FIRST_TELEM &&
                                pitchSource <= MIXSRC_LAST_TELEM;
    const int32_t rollValue = rollTelemetry
                                  ? sourceDisplayValue(rollSource)
                                  : calcRESXto100(getValue(rollSource)) * 60 / 100;
    const int32_t pitchValue = pitchTelemetry
                                   ? sourceDisplayValue(pitchSource)
                                   : calcRESXto100(getValue(pitchSource)) * 45 / 100;
    const int32_t roll =
        attitudeAvailable ? limit<int32_t>(-60, rollValue, 60) : 0;
    const int32_t pitch =
        attitudeAvailable ? limit<int32_t>(-45, pitchValue, 45) : 0;

    const float angle = roll * 3.14159265f / 180.0f;
    const float cs = cosf(angle);
    const float sn = sinf(angle);
    const coord_t cx = width() / 2;
    const coord_t cy = TITLE_HEIGHT + (height() - TITLE_HEIGHT) / 2 + pitch / 3;

    setHorizonLine(horizonPoints, cx, cy, HORIZON_HALF_W, cs, sn);
    lv_line_set_points(horizon, horizonPoints, 2);
    // Dotted upper attitude arc, attached to the moving zero-pitch line.
    // Use the same roll rotation and pitch translation as the horizon.
    for (uint8_t i = 0; i < ARC_DOT_COUNT; ++i) {
      const float theta = 3.14159265f * i / (ARC_DOT_COUNT - 1);
      // A true semicircle: equal horizontal and vertical radii.
      // Endpoints intersect the moving zero-pitch line between the 0 and 20 markers.
      const float localX = -cosf(theta) * ARC_RADIUS;
      const float localY = -sinf(theta) * ARC_RADIUS;
      const float x = cx + localX * cs - localY * sn;
      const float y = cy + localX * sn + localY * cs;
      arcPoints[i][0] = {(lv_coord_t)x, (lv_coord_t)y};
      arcPoints[i][1] = {(lv_coord_t)(x + 1), (lv_coord_t)y};
      lv_line_set_points(arcDots[i], arcPoints[i], 2);
    }
    // Lower semicircle: clock-style radial ticks, anchored on the same
    // 72-pixel circle as the upper dots. The first tick on either side
    // of the horizon is short; lengths alternate toward six o'clock.
    for (uint8_t side = 0; side < 2; ++side) {
      for (uint8_t i = 0; i < BAR_COUNT_PER_SIDE; ++i) {
        const uint8_t index = side * BAR_COUNT_PER_SIDE + i;
        const float theta = 3.14159265f * (i + 1) /
                            (2 * BAR_COUNT_PER_SIDE + 1);
        const float radialX = (side == 0 ? -1.0f : 1.0f) * cosf(theta);
        const float radialY = sinf(theta);
        const float barHeight = (i % 2 == 0) ? BAR_SHORT_H : BAR_LONG_H;
        const float localX = radialX * ARC_RADIUS;
        const float localY = radialY * ARC_RADIUS;
        const float x = cx + localX * cs - localY * sn;
        const float y = cy + localX * sn + localY * cs;
        barPoints[index][0] = {(lv_coord_t)x, (lv_coord_t)y};
        barPoints[index][1] = {
            (lv_coord_t)(x + barHeight * (radialX * cs - radialY * sn)),
            (lv_coord_t)(y + barHeight * (radialX * sn + radialY * cs))};
        lv_line_set_points(lowerBars[index], barPoints[index], 2);
      }
    }
    for (uint8_t i = 0; i < 6; ++i) {
      const int8_t pitchStep = (i < 3) ? -(3 - i) : (i - 2);
      const coord_t offset = pitchStep * LADDER_GAP;
      const coord_t lx = cx + (coord_t)(-sn * offset);
      const coord_t ly = cy + (coord_t)(cs * offset);
      const uint8_t distance = pitchStep < 0 ? -pitchStep : pitchStep;
      const coord_t halfWidth = distance == 3 ? LADDER_HALF_W - 18 :
                                  (distance == 2 ? LADDER_HALF_W :
                                                   LADDER_HALF_W - 12);
      setHorizonLine(ladderPoints[i], lx, ly, halfWidth, cs, sn);
      lv_line_set_points(ladder[i], ladderPoints[i], 2);
    }

    setScaleLabelPair(scaleLabels[0], scaleLabels[1], ladderPoints[1]);
    setScaleLabelPair(scaleLabels[2], scaleLabels[3], horizonPoints);
    setScaleLabelPair(scaleLabels[4], scaleLabels[5], ladderPoints[4]);
    char readout[16];
    snprintf(readout, sizeof(readout), "R%+ld", (long)roll);
    rollLabel->setText(readout);
    const char* statusText = liveFeed ? "[ FLIGHT SYNCED ]" : "DISCONNECTED";
    statusLabel->setText(statusText);
    const coord_t statusW = getTextWidth(statusText, 0, FONT(XS)) + 8;
    const coord_t reticleY = TITLE_HEIGHT + (height() - TITLE_HEIGHT) / 2;
    const coord_t statusH = getFontHeight(FONT(XS));
    const coord_t statusY =
        reticleY - getFontHeight(FONT(XS)) - statusH / 2;
    lv_obj_set_pos(statusBadge->getLvObj(), (width() - statusW) / 2,
                   statusY);
    lv_obj_set_width(statusBadge->getLvObj(), statusW);
    lv_obj_set_height(statusBadge->getLvObj(), statusH);
    lv_obj_set_width(statusLabel->getLvObj(), statusW);
    lv_obj_set_height(statusLabel->getLvObj(), statusH);
    lv_obj_move_foreground(statusBadge->getLvObj());
    for (auto line : reticle)
      if (line) lv_obj_move_foreground(line);
    if (fixedScalePointer)
      lv_obj_move_foreground(fixedScalePointer);
    snprintf(readout, sizeof(readout), "P%+ld", (long)pitch);
    pitchLabel->setText(readout);
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (!loaded || deleted()) return;
    // Keep the moving elevation ladder subdued like the disconnected visual;
    // the fixed aircraft reticle remains bright and independently readable.
    if (horizon)
      etx_line_color_from_flags(horizon,
                                COLOR2FLAGS(COLOR_THEME_DISABLED_INDEX));
    for (uint8_t i = 0; i < ARC_DOT_COUNT; ++i)
      if (arcDots[i])
        etx_line_color_from_flags(arcDots[i],
                                  COLOR2FLAGS(COLOR_THEME_DISABLED_INDEX));
    for (uint8_t i = 0; i < BAR_COUNT; ++i)
      if (lowerBars[i])
        etx_line_color_from_flags(lowerBars[i],
                                  COLOR2FLAGS(COLOR_THEME_DISABLED_INDEX));
    for (uint8_t i = 0; i < 6; ++i)
      if (ladder[i])
        etx_line_color_from_flags(ladder[i],
                                  COLOR2FLAGS(COLOR_THEME_DISABLED_INDEX));
    for (uint8_t i = 0; i < 3; ++i)
      if (reticle[i]) etx_line_color_from_flags(reticle[i], textColor);
    if (statusLabel)
      etx_txt_color_from_flags(statusLabel->getLvObj(), textColor);
    if (statusBadge) {
      lv_obj_set_style_bg_color(statusBadge->getLvObj(), lv_color_black(),
                                LV_PART_MAIN);
      lv_obj_set_style_bg_opa(statusBadge->getLvObj(), LV_OPA_COVER,
                              LV_PART_MAIN);
    }
    if (rollLabel)
      etx_txt_color_from_flags(rollLabel->getLvObj(), textColor);
    if (pitchLabel)
      etx_txt_color_from_flags(pitchLabel->getLvObj(), textColor);
    for (auto label : scaleLabels)
      if (label)
        etx_txt_color_from_flags(label->getLvObj(),
                                 COLOR2FLAGS(COLOR_THEME_DISABLED_INDEX));
    if (fixedScalePointer)
      lv_obj_set_style_line_color(fixedScalePointer, lv_color_white(),
                                  LV_PART_MAIN);
    for (auto skull : {leftSkull, rightSkull}) {
      if (skull) {
        lv_obj_set_style_img_recolor(
            skull->getLvObj(), makeLvColor(colorToRGB(textColor)),
            LV_PART_MAIN);
        lv_obj_set_style_img_recolor_opa(skull->getLvObj(), LV_OPA_COVER,
                                         LV_PART_MAIN);
      }
    }
  }

  static const WidgetOption options[];

 protected:
  void buildBody() override
  {
    horizon = lv_line_create(lvobj);
    lv_obj_set_style_line_width(horizon, 1, LV_PART_MAIN);
    for (uint8_t i = 0; i < ARC_DOT_COUNT; ++i) {
      arcDots[i] = lv_line_create(lvobj);
      lv_obj_set_style_line_width(arcDots[i], 1, LV_PART_MAIN);
    }
    for (uint8_t i = 0; i < BAR_COUNT; ++i) {
      lowerBars[i] = lv_line_create(lvobj);
      lv_obj_set_style_line_width(lowerBars[i], 1, LV_PART_MAIN);
    }
    for (uint8_t i = 0; i < 6; ++i) {
      ladder[i] = lv_line_create(lvobj);
      lv_obj_set_style_line_width(ladder[i], 1, LV_PART_MAIN);
    }

    const coord_t cx = width() / 2;
    const coord_t cy = TITLE_HEIGHT + (height() - TITLE_HEIGHT) / 2;
    reticlePoints[0][0] = {(lv_coord_t)(cx - RETICLE_W), (lv_coord_t)cy};
    reticlePoints[0][1] = {(lv_coord_t)(cx - 4), (lv_coord_t)cy};
    reticlePoints[1][0] = {(lv_coord_t)(cx + 4), (lv_coord_t)cy};
    reticlePoints[1][1] = {(lv_coord_t)(cx + RETICLE_W), (lv_coord_t)cy};
    reticlePoints[2][0] = {(lv_coord_t)cx, (lv_coord_t)cy};
    reticlePoints[2][1] = {(lv_coord_t)cx, (lv_coord_t)(cy + 8)};
    for (uint8_t i = 0; i < 3; ++i) {
      reticle[i] = lv_line_create(lvobj);
      lv_obj_set_style_line_width(reticle[i], 2, LV_PART_MAIN);
      lv_line_set_points(reticle[i], reticlePoints[i], 2);
    }

    const coord_t readoutWidth = (width() - 2 * PAD_SMALL) / 3;
    const coord_t readoutY = TITLE_HEIGHT + PAD_TINY;
    rollLabel = new StaticText(
        this, {PAD_SMALL, readoutY, readoutWidth,
               EdgeTxStyles::STD_FONT_HEIGHT},
        "R+0", COLOR_THEME_PRIMARY2_INDEX, FONT(XS));
    pitchLabel = new StaticText(
        this, {PAD_SMALL + readoutWidth * 2, readoutY, readoutWidth,
               EdgeTxStyles::STD_FONT_HEIGHT},
        "P+0", COLOR_THEME_PRIMARY2_INDEX, FONT(XS) | RIGHT);

    const coord_t statusH = getFontHeight(FONT(XS));
    const coord_t statusW = getTextWidth("DISCONNECTED", 0, FONT(XS)) + 8;
    const coord_t statusY = cy - getFontHeight(FONT(XS)) - statusH / 2;
    statusBadge = new Window(
        this, {(coord_t)((width() - statusW) / 2),
               statusY, statusW, statusH});
    statusBadge->setWindowFlag(NO_FOCUS | NO_CLICK);
    lv_obj_set_style_border_width(statusBadge->getLvObj(), 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(statusBadge->getLvObj(), 0, LV_PART_MAIN);
    lv_obj_set_style_radius(statusBadge->getLvObj(), 0, LV_PART_MAIN);
    etx_solid_bg(statusBadge->getLvObj(), COLOR_BLACK_INDEX);
    statusLabel = new StaticText(
        statusBadge, {0, 0, statusW, statusH}, "DISCONNECTED",
        COLOR_THEME_PRIMARY2_INDEX, FONT(XS) | CENTERED);

    static const char* scaleText[] = {"20", "20", "0", "0", "20", "20"};
    for (uint8_t i = 0; i < 6; ++i) {
      scaleLabels[i] = new StaticText(
          this, {0, 0, SCALE_LABEL_W, getFontHeight(FONT(XS))},
          scaleText[i], COLOR_THEME_DISABLED_INDEX,
          FONT(XS) | (i % 2 == 0 ? RIGHT : LEFT));
    }
    lv_obj_add_flag(scaleLabels[2]->getLvObj(), LV_OBJ_FLAG_HIDDEN);
    fixedScalePointer = lv_obj_create(lvobj);
    lv_obj_set_size(fixedScalePointer, 7, 7);
    lv_obj_set_style_bg_opa(fixedScalePointer, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(fixedScalePointer, 0, LV_PART_MAIN);
    lv_obj_clear_flag(fixedScalePointer, LV_OBJ_FLAG_CLICKABLE);
    static const bool pointerPointsRight = true;
    lv_obj_add_event_cb(fixedScalePointer, drawFilledPointer,
                        LV_EVENT_DRAW_POST,
                        const_cast<bool*>(&pointerPointsRight));
    lv_obj_set_pos(fixedScalePointer,
                   width() / 2 - HORIZON_HALF_W - 9,
                   TITLE_HEIGHT + (height() - TITLE_HEIGHT) / 2 - 3);

    const coord_t skullY =
        TITLE_HEIGHT + (height() - TITLE_HEIGHT - SKULL_H) / 2;
    leftSkull = new StaticIcon(this, SKULL_LEFT_X_INSET, skullY, ICON_SKULL_OPEN,
                               COLOR_THEME_PRIMARY2_INDEX);
    rightSkull = new StaticIcon(this, width() - SKULL_RIGHT_X_INSET - SKULL_W,
                                skullY, ICON_SKULL_CLOSE,
                                COLOR_THEME_PRIMARY2_INDEX);
  }

  static void setHorizonLine(lv_point_t* points, coord_t cx, coord_t cy,
                             coord_t halfWidth, float cs, float sn)
  {
    points[0] = {(lv_coord_t)(cx - cs * halfWidth),
                 (lv_coord_t)(cy - sn * halfWidth)};
    points[1] = {(lv_coord_t)(cx + cs * halfWidth),
                 (lv_coord_t)(cy + sn * halfWidth)};
  }

  static void setScaleLabelPair(StaticText* left, StaticText* right,
                                const lv_point_t* points)
  {
    if (!left || !right) return;
    const coord_t labelH = getFontHeight(FONT(XS));
    const coord_t labelY = points[0].y - labelH / 2;
    lv_obj_set_pos(left->getLvObj(), points[0].x - SCALE_LABEL_W - 3,
                   labelY);
    lv_obj_set_pos(right->getLvObj(), points[1].x + 3,
                   points[1].y - labelH / 2);
  }

  static constexpr uint8_t ARC_DOT_COUNT = 33;
  static constexpr uint8_t BAR_COUNT_PER_SIDE = 7;
  static constexpr uint8_t BAR_COUNT = BAR_COUNT_PER_SIDE * 2;
  lv_obj_t* horizon = nullptr;
  lv_obj_t* arcDots[ARC_DOT_COUNT] = {nullptr};
  lv_point_t arcPoints[ARC_DOT_COUNT][2];
  lv_obj_t* lowerBars[BAR_COUNT] = {nullptr};
  lv_point_t barPoints[BAR_COUNT][2];
  lv_obj_t* ladder[6] = {nullptr};
  lv_obj_t* reticle[3] = {nullptr};
  lv_obj_t* fixedScalePointer = nullptr;
  
  StaticText* statusLabel = nullptr;
  Window* statusBadge = nullptr;
  StaticText* rollLabel = nullptr;
  StaticText* pitchLabel = nullptr;
  StaticText* scaleLabels[6] = {nullptr};
  StaticIcon* leftSkull = nullptr;
  StaticIcon* rightSkull = nullptr;
  lv_point_t horizonPoints[2];
  lv_point_t ladderPoints[6][2];
  lv_point_t reticlePoints[3][2];

  static LAYOUT_VAL_SCALED(ARC_RADIUS, 72)
  static LAYOUT_VAL_SCALED(BAR_SPACING, 9)
  static LAYOUT_VAL_SCALED(BAR_SHORT_H, 5)
  static LAYOUT_VAL_SCALED(BAR_LONG_H, 11)
  static LAYOUT_VAL_SCALED(HORIZON_HALF_W, 92)
  static LAYOUT_VAL_SCALED(LADDER_HALF_W, 35)
  static LAYOUT_VAL_SCALED(LADDER_GAP, 15)
  static LAYOUT_VAL_SCALED(RETICLE_W, 27)
  static LAYOUT_VAL_SCALED(SKULL_LEFT_X_INSET, 10)
  static LAYOUT_VAL_SCALED(SKULL_RIGHT_X_INSET, 20)
  static LAYOUT_VAL_SCALED(SKULL_W, 40)
  static LAYOUT_VAL_SCALED(SKULL_H, 45)
  static LAYOUT_VAL_SCALED(SCALE_LABEL_W, 18)
};

const WidgetOption AttitudeWidget::options[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {"Roll source", WidgetOption::Source, MIXSRC_NONE},
    {"Pitch source", WidgetOption::Source, MIXSRC_NONE},
    {"Telemetry source", WidgetOption::Source, MIXSRC_NONE},
    {nullptr, WidgetOption::Bool}};

class LinkAnalyzerWidget : public DedsecWindowWidget
{
 public:
  LinkAnalyzerWidget(const WidgetFactory* factory, Window* parent,
                     const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "LINK ANALYZER_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !statusLabel) return;
    auto widgetData = getPersistentData();
    const mixsrc_t lqSource = widgetData->options[4].value.unsignedValue;
    const mixsrc_t rssiSource = widgetData->options[5].value.unsignedValue;
    const mixsrc_t snrSource = widgetData->options[6].value.unsignedValue;
    const mixsrc_t powerSource = widgetData->options[7].value.unsignedValue;
    const bool linked = TELEMETRY_STREAMING();
    const int32_t quality = sourceIsFresh(lqSource)
                                ? limit<int32_t>(0, sourceDisplayValue(lqSource), 100)
                                : (linked ? limit<int32_t>(0, TELEMETRY_RSSI(), 100) : 0);

    statusLabel->setText(linked ? "[ LINKED ]" : "  LINK LOST  ");
    metricLabels[0]->setText((std::string("LQ\n") + sourceValueText(lqSource)).c_str());
    metricLabels[1]->setText((std::string("RSSI\n") + sourceValueText(rssiSource)).c_str());
    metricLabels[2]->setText((std::string("SNR\n") + sourceValueText(snrSource)).c_str());
    metricLabels[3]->setText((std::string("RF PWR\n") + sourceValueText(powerSource)).c_str());

    const uint8_t activeBars = (quality + 9) / 10;
    for (uint8_t i = 0; i < 10; ++i) {
      barActive[i] = i < activeBars;
      lv_obj_set_style_bg_opa(bars[i],
                              barActive[i] ? LV_OPA_COVER : LV_OPA_TRANSP,
                              LV_PART_MAIN);
      lv_obj_invalidate(bars[i]);
    }
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (!loaded || deleted()) return;
    if (statusLabel)
      etx_txt_color_from_flags(statusLabel->getLvObj(), textColor);
    for (uint8_t i = 0; i < 4; ++i)
      if (metricLabels[i])
        etx_txt_color_from_flags(metricLabels[i]->getLvObj(), textColor);
    for (uint8_t i = 0; i < 10; ++i)
      if (bars[i]) etx_bg_color_from_flags(bars[i], accentColor);
  }

  static const WidgetOption options[];

 protected:
  void buildBody() override
  {
    statusLabel = new StaticText(
        this, {PAD_SMALL, TITLE_HEIGHT + PAD_TINY, width() - 2 * PAD_SMALL,
               EdgeTxStyles::STD_FONT_HEIGHT},
        "  LINK LOST  ", COLOR_THEME_PRIMARY2_INDEX, FONT(XS) | CENTERED);

    const coord_t metricY = TITLE_HEIGHT + EdgeTxStyles::STD_FONT_HEIGHT;
    const coord_t metricW = width() / 4;
    for (uint8_t i = 0; i < 4; ++i) {
      metricLabels[i] = new StaticText(
          this, {i * metricW, metricY,
                 i == 3 ? width() - i * metricW : metricW,
                 EdgeTxStyles::STD_FONT_HEIGHT * 2},
          i == 0 ? "LQ\n--" : (i == 1 ? "RSSI\n--" :
                                (i == 2 ? "SNR\n--" : "RF PWR\n--")),
          COLOR_THEME_PRIMARY2_INDEX, FONT(XS) | CENTERED);
    }

    const coord_t gap = PAD_TINY;
    const coord_t barW = (width() - PAD_SMALL * 2 - gap * 9) / 10;
    const coord_t barBottom = height() - PAD_SMALL;
    for (uint8_t i = 0; i < 10; ++i) {
      const coord_t barH = 3 + i;
      bars[i] = lv_obj_create(lvobj);
      lv_obj_set_pos(bars[i], PAD_SMALL + i * (barW + gap), barBottom - barH);
      lv_obj_set_size(bars[i], barW, barH);
      lv_obj_set_style_border_width(bars[i], 0, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(bars[i], LV_OPA_TRANSP, LV_PART_MAIN);
      lv_obj_clear_flag(bars[i], LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_event_cb(bars[i], drawInactiveDither, LV_EVENT_DRAW_POST,
                          this);
    }
  }

  static void drawInactiveDither(lv_event_t* event)
  {
    auto widget =
        static_cast<LinkAnalyzerWidget*>(lv_event_get_user_data(event));
    lv_obj_t* bar = lv_event_get_target(event);
    uint8_t index = 0;
    while (index < 10 && widget->bars[index] != bar) ++index;
    if (index >= 10 || widget->barActive[index]) return;

    lv_draw_ctx_t* drawCtx = lv_event_get_draw_ctx(event);
    if (!drawCtx) return;

    lv_area_t area;
    lv_obj_get_coords(bar, &area);
    lv_draw_rect_dsc_t pixelStyle;
    lv_draw_rect_dsc_init(&pixelStyle);
    pixelStyle.bg_color = lv_obj_get_style_bg_color(bar, LV_PART_MAIN);
    pixelStyle.bg_opa = LV_OPA_40;
    pixelStyle.border_opa = LV_OPA_TRANSP;

    constexpr lv_coord_t pixel = 2;
    constexpr lv_coord_t step = 4;
    uint8_t row = 0;
    for (lv_coord_t y = area.y1; y <= area.y2; y += pixel, ++row) {
      const lv_coord_t offset = (row & 1) ? pixel : 0;
      for (lv_coord_t x = area.x1 + offset; x <= area.x2; x += step) {
        lv_area_t dot = {x, y,
                         std::min<lv_coord_t>(x + pixel - 1, area.x2),
                         std::min<lv_coord_t>(y + pixel - 1, area.y2)};
        lv_draw_rect(drawCtx, &pixelStyle, &dot);
      }
    }
  }

  StaticText* statusLabel = nullptr;
  StaticText* metricLabels[4] = {nullptr};
  lv_obj_t* bars[10] = {nullptr};
  bool barActive[10] = {false};
};

const WidgetOption LinkAnalyzerWidget::options[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {"Link quality", WidgetOption::Source, MIXSRC_NONE},
    {"RSSI source", WidgetOption::Source, MIXSRC_NONE},
    {"SNR source", WidgetOption::Source, MIXSRC_NONE},
    {"RF power", WidgetOption::Source, MIXSRC_NONE},
    {nullptr, WidgetOption::Bool}};

class GimbalControlWidget : public DedsecWindowWidget
{
 public:
  static const WidgetOption options[];

  GimbalControlWidget(const WidgetFactory* factory, Window* parent,
                      const rect_t& rect, int screenNum, int zoneNum) :
      DedsecWindowWidget(factory, parent, rect, screenNum, zoneNum,
                         "STREAM://DSEC/INPUTS_")
  {
  }

  void foreground() override
  {
    if (!loaded || deleted() || !markers[0] || !markers[1]) return;

    auto widgetData = getPersistentData();
    const mixsrc_t pitModeSource =
        widgetData->options[12].value.unsignedValue;
    const bool pitModeActive =
        pitModeSource != MIXSRC_NONE && getValue(pitModeSource) > 0;

    if (recordBadge && recordLabel) {
      const bool recording = !pitModeActive && TELEMETRY_STREAMING();
      const uint32_t now = get_tmr10ms();
      const char* recordTextValue = nullptr;
      if (pitModeActive) {
        recordTextValue = "x:/corrupted";
        telemetryStart10ms = now;
        telemetryWasStreaming = false;
      } else if (recording) {
        if (!telemetryWasStreaming) telemetryStart10ms = now;
        const uint32_t elapsedSeconds = (now - telemetryStart10ms) / 100;
        const uint32_t minutes = elapsedSeconds / 60;
        const uint32_t seconds = elapsedSeconds % 60;
        char recordText[20];
        snprintf(recordText, sizeof(recordText), "rec: %02lu:%02lu",
                 (unsigned long)minutes, (unsigned long)seconds);
        recordLabel->setText(recordText);
      } else {
        telemetryStart10ms = now;
        recordTextValue = "play >";
      }
      if (recordTextValue) recordLabel->setText(recordTextValue);
      telemetryWasStreaming = recording;
      const coord_t recordWidth =
          pitModeActive ? getTextWidth("x:/corrupted", 0, FONT(XS)) + 8
                        : (recording ? 66 : 36);
      lv_obj_set_width(recordBadge->getLvObj(), recordWidth);
      lv_obj_set_width(recordLabel->getLvObj(), recordWidth);
    }
    if (monitorBadge && monitorLabel) {
      const bool digital =
          widgetData->options[4].value.unsignedValue == 2;
      const char* monitorText =
          pitModeActive ? "fpv > error"
                        : (digital ? "fpv > digital" : "fpv > analog");
      const coord_t monitorWidth =
          getTextWidth(monitorText, 0, FONT(XS)) + 8;
      monitorLabel->setText(monitorText);
      lv_obj_set_x(monitorBadge->getLvObj(),
                   width() - PAD_SMALL - monitorWidth);
      lv_obj_set_width(monitorBadge->getLvObj(), monitorWidth);
      lv_obj_set_width(monitorLabel->getLvObj(), monitorWidth - 4);
    }

    // Preserve the GIF timing: five distinct frames, each held for 200 ms,
    // looping continuously with no duplicated frame or added pause.
    const uint8_t frameIndex = (get_tmr10ms() / 20) % 5;
    static const EdgeTxIcon pilotFrames[] = {
        ICON_DRONE_PILOT_1, ICON_DRONE_PILOT_2, ICON_DRONE_PILOT_3,
        ICON_DRONE_PILOT_4, ICON_DRONE_PILOT_5};
    static const EdgeTxIcon disconnectFrames[] = {
        ICON_DRONE_DISCONNECT_1, ICON_DRONE_DISCONNECT_2,
        ICON_DRONE_DISCONNECT_3, ICON_DRONE_DISCONNECT_4,
        ICON_DRONE_DISCONNECT_5};
    const EdgeTxIcon pilotFrame =
        pitModeActive ? disconnectFrames[frameIndex] : pilotFrames[frameIndex];
    if (pilotBackground) pilotBackground->setIcon(pilotFrame);

    static const char* modeNames[] = {
        "[ CRASHED ]", "[ RESCUE INITIATED ]", "[ ALARM TRIGGERED ]",
        "[ SURVEILLANCE ]", "[ ANGLE MODE ]", "[ HORIZON MODE ]"};
    static const uint8_t modeOptionIndexes[] = {6, 7, 8, 11, 10, 9};
    const char* activeMode = pitModeActive ? "[ TRANSMISSION LOST ]" : nullptr;
    char customAngleMode[40] = {};
    for (uint8_t i = 0; !pitModeActive && i < 6; ++i) {
      const mixsrc_t source =
          widgetData->options[modeOptionIndexes[i]].value.unsignedValue;
      if (source != MIXSRC_NONE && getValue(source) > 0) {
        if (i == 4 &&
            !widgetData->options[5].value.stringValue.empty()) {
          snprintf(customAngleMode, sizeof(customAngleMode), "[ %s ]",
                   widgetData->options[5].value.stringValue.c_str());
          activeMode = customAngleMode;
        } else {
          activeMode = modeNames[i];
        }
        break;
      }
    }
    if (modeBadge && modeLabel) {
      if (activeMode) {
        const coord_t horizontalPad = 8;
        coord_t badgeWidth =
            getTextWidth(activeMode, 0, FONT(XS)) + horizontalPad;
        const coord_t maximumWidth = width() - PAD_SMALL * 4;
        if (badgeWidth > maximumWidth) badgeWidth = maximumWidth;
        lv_obj_set_x(modeBadge->getLvObj(), (width() - badgeWidth) / 2);
        lv_obj_set_width(modeBadge->getLvObj(), badgeWidth);
        lv_obj_set_width(modeLabel->getLvObj(), badgeWidth);
        modeLabel->setText(activeMode);
        lv_obj_clear_flag(modeBadge->getLvObj(), LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(modeLabel->getLvObj(), LV_OBJ_FLAG_HIDDEN);
      } else {
        lv_obj_add_flag(modeBadge->getLvObj(), LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(modeLabel->getLvObj(), LV_OBJ_FLAG_HIDDEN);
      }
    }

    setMarker(0, calibratedAnalogs[ADC_MAIN_LH],
              calibratedAnalogs[ADC_MAIN_LV]);
    setMarker(1, calibratedAnalogs[ADC_MAIN_RH],
              calibratedAnalogs[ADC_MAIN_RV]);
  }

  void update() override
  {
    DedsecWindowWidget::update();
    if (!loaded || deleted()) return;

    const lv_color_t accent = makeLvColor(colorToRGB(accentColor));
    if (pilotBackground) {
      lv_obj_set_style_img_recolor(
          pilotBackground->getLvObj(), makeLvColor(colorToRGB(textColor)),
          LV_PART_MAIN);
      lv_obj_set_style_img_recolor_opa(pilotBackground->getLvObj(),
                                       LV_OPA_COVER, LV_PART_MAIN);
    }
    if (modeBadge) {
      lv_obj_set_style_bg_color(modeBadge->getLvObj(), lv_color_black(),
                                LV_PART_MAIN);
      lv_obj_set_style_bg_opa(modeBadge->getLvObj(), LV_OPA_COVER,
                              LV_PART_MAIN);
    }
    if (modeLabel)
      etx_txt_color_from_flags(modeLabel->getLvObj(), textColor);
    if (recordBadge) {
      lv_obj_set_style_bg_color(recordBadge->getLvObj(), lv_color_black(),
                                LV_PART_MAIN);
      lv_obj_set_style_bg_opa(recordBadge->getLvObj(), LV_OPA_COVER,
                              LV_PART_MAIN);
    }
    if (monitorBadge) {
      lv_obj_set_style_bg_color(monitorBadge->getLvObj(), lv_color_black(),
                                LV_PART_MAIN);
      lv_obj_set_style_bg_opa(monitorBadge->getLvObj(), LV_OPA_COVER,
                              LV_PART_MAIN);
    }
    if (recordLabel)
      etx_txt_color_from_flags(recordLabel->getLvObj(), textColor);
    if (monitorLabel)
      etx_txt_color_from_flags(monitorLabel->getLvObj(), textColor);
    for (uint8_t i = 0; i < 2; ++i) {
      if (boxes[i])
        lv_obj_set_style_border_color(boxes[i], accent, LV_PART_MAIN);
      
      if (markers[i]) etx_bg_color_from_flags(markers[i], accentColor);
      for (uint8_t dot = 0; dot < TRAIL_POINTS; ++dot)
        if (trailDots[i][dot])
          etx_bg_color_from_flags(trailDots[i][dot], accentColor);
      for (uint8_t line = 0; line < 2; ++line)
        if (crossLines[i][line])
          etx_line_color_from_flags(crossLines[i][line], accentColor);
      for (uint8_t tick = 0; tick < 4; ++tick)
        if (edgeTickLines[i][tick])
          etx_line_color_from_flags(edgeTickLines[i][tick], accentColor);
    }
  }

 protected:
  static constexpr uint8_t TRAIL_POINTS = 10;
  static constexpr coord_t TRAIL_DOT_SIZE = 2;
  static constexpr coord_t TRAIL_MIN_MOVE = 2;
  static constexpr tmr10ms_t TRAIL_SAMPLE_PERIOD = 5;
  static constexpr tmr10ms_t TRAIL_LIFETIME = 60;
  static constexpr coord_t POINTER_SIZE = 6;

  void buildBody() override
  {
    // The supplied artwork is sized to the full inner widget area.  Keep it
    // behind the title, frame, boxes and live markers.
    pilotBackground = new StaticIcon(this, 1, 1, ICON_DRONE_PILOT_1,
                                     COLOR_THEME_PRIMARY2_INDEX);
    lv_obj_move_background(pilotBackground->getLvObj());

    // Small OSD readouts sit over the artwork at the upper corners. Their
    // opaque black backing keeps both labels readable over every GIF frame.
    const coord_t osdY = TITLE_HEIGHT + PAD_TINY;
    const coord_t osdH = 14;
    const coord_t recordW = 36;
    const coord_t monitorW = 78;
    recordBadge = new Window(this, {PAD_SMALL, osdY, recordW, osdH});
    recordBadge->setWindowFlag(NO_FOCUS | NO_CLICK);
    lv_obj_set_style_border_width(recordBadge->getLvObj(), 0, LV_PART_MAIN);
    recordLabel = new StaticText(recordBadge, {0, 0, recordW, osdH},
                                 "play >", COLOR_THEME_PRIMARY2_INDEX,
                                 FONT(XS));

    monitorBadge = new Window(
        this, {(coord_t)(width() - PAD_SMALL - monitorW), osdY,
               monitorW, osdH});
    monitorBadge->setWindowFlag(NO_FOCUS | NO_CLICK);
    lv_obj_set_style_border_width(monitorBadge->getLvObj(), 0, LV_PART_MAIN);
    monitorLabel = new StaticText(
        monitorBadge, {2, 0, monitorW - 4, osdH}, "fpv > analog",
        COLOR_THEME_PRIMARY2_INDEX, FONT(XS) | RIGHT);

    // One fixed-position mode badge occupies the visual center of the upper
    // half. Priority is the order of the source options: the most important
    // active mode wins without moving the badge or the gimbal controls.
    const coord_t upperBottom =
        TITLE_HEIGHT + (height() - TITLE_HEIGHT) / 2;
    const coord_t availableBadgeW = width() - PAD_SMALL * 4;
    const coord_t badgeW = availableBadgeW < 112 ? availableBadgeW : 112;
    const coord_t badgeH = 16;
    const coord_t badgeY =
        TITLE_HEIGHT + (upperBottom - TITLE_HEIGHT - badgeH) / 2;
    modeBadge = new Window(this,
                           {(coord_t)((width() - badgeW) / 2), badgeY,
                            badgeW, badgeH});
    modeBadge->setWindowFlag(NO_FOCUS | NO_CLICK);
    lv_obj_set_style_border_width(modeBadge->getLvObj(), 0, LV_PART_MAIN);
    modeLabel = new StaticText(modeBadge, {0, 0, badgeW, badgeH}, "",
                               COLOR_THEME_PRIMARY2_INDEX,
                               FONT(XS) | CENTERED);
    lv_obj_add_flag(modeBadge->getLvObj(), LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(modeLabel->getLvObj(), LV_OBJ_FLAG_HIDDEN);

    // Reserve the upper half for a future image. The live controls occupy
    // only the lower half of the widget.
    const coord_t lowerTop =
        TITLE_HEIGHT + (height() - TITLE_HEIGHT) / 2;
    const coord_t availableH = height() - lowerTop - PAD_SMALL * 2;
    const coord_t availableW = (width() - PAD_SMALL * 3) / 2;
    gimbalSize = min(availableH, availableW);
    if (gimbalSize < 16) gimbalSize = 16;

    const coord_t y = height() - PAD_SMALL - gimbalSize - 5;
    const coord_t leftX = width() / 4 - gimbalSize / 2;
    const coord_t rightX = width() * 3 / 4 - gimbalSize / 2;
    buildGimbal(0, leftX, y);
    buildGimbal(1, rightX, y);
  }

  void buildGimbal(uint8_t index, coord_t x, coord_t y)
  {
    boxes[index] = lv_obj_create(lvobj);
    lv_obj_set_pos(boxes[index], x, y);
    lv_obj_set_size(boxes[index], gimbalSize, gimbalSize);
    lv_obj_set_style_bg_opa(boxes[index], LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(boxes[index], 1, LV_PART_MAIN);
    lv_obj_clear_flag(boxes[index], LV_OBJ_FLAG_CLICKABLE);

    boxX[index] = x;
    boxY[index] = y;
    pointerPointsRight[index] = index == 0;
    stickPointers[index] = lv_obj_create(lvobj);
    lv_obj_set_size(stickPointers[index], POINTER_SIZE + 1,
                    POINTER_SIZE + 1);
    lv_obj_set_style_bg_opa(stickPointers[index], LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(stickPointers[index], 0, LV_PART_MAIN);
    lv_obj_clear_flag(stickPointers[index], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(stickPointers[index], drawFilledPointer,
                        LV_EVENT_DRAW_POST, &pointerPointsRight[index]);

    topPointers[index] = lv_obj_create(lvobj);
    lv_obj_set_size(topPointers[index], POINTER_SIZE + 1,
                    POINTER_SIZE + 1);
    lv_obj_set_style_bg_opa(topPointers[index], LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(topPointers[index], 0, LV_PART_MAIN);
    lv_obj_clear_flag(topPointers[index], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(topPointers[index], drawFilledDownPointer,
                        LV_EVENT_DRAW_POST, nullptr);

    const lv_coord_t center = gimbalSize / 2;
    const lv_coord_t guideLength =
        min((coord_t)6, (coord_t)(gimbalSize / 6));
    const lv_coord_t crossHalf = guideLength;
    crossPoints[index][0][0] = {(lv_coord_t)(center - crossHalf), center};
    crossPoints[index][0][1] = {(lv_coord_t)(center + crossHalf), center};
    crossPoints[index][1][0] = {center, (lv_coord_t)(center - crossHalf)};
    crossPoints[index][1][1] = {center, (lv_coord_t)(center + crossHalf)};
    for (uint8_t line = 0; line < 2; ++line) {
      crossLines[index][line] = lv_line_create(boxes[index]);
      lv_obj_set_style_line_width(crossLines[index][line], 1, LV_PART_MAIN);
      lv_line_set_points(crossLines[index][line],
                         crossPoints[index][line], 2);
    }

    // Short edge ticks retain the existing guide thickness while leaving the
    // square open and uncluttered around the compact center cross.
    const lv_coord_t tickEnd = 1 + guideLength;
    edgeTickPoints[index][0][0] = {center, 1};
    edgeTickPoints[index][0][1] = {center, tickEnd};
    edgeTickPoints[index][1][0] = {center, (lv_coord_t)(gimbalSize - 2)};
    edgeTickPoints[index][1][1] = {
        center, (lv_coord_t)(gimbalSize - 1 - tickEnd)};
    edgeTickPoints[index][2][0] = {1, center};
    edgeTickPoints[index][2][1] = {tickEnd, center};
    edgeTickPoints[index][3][0] = {
        (lv_coord_t)(gimbalSize - 2), center};
    edgeTickPoints[index][3][1] = {
        (lv_coord_t)(gimbalSize - 1 - tickEnd), center};
    for (uint8_t tick = 0; tick < 4; ++tick) {
      edgeTickLines[index][tick] = lv_line_create(boxes[index]);
      lv_obj_set_style_line_width(edgeTickLines[index][tick], 1,
                                  LV_PART_MAIN);
      lv_line_set_points(edgeTickLines[index][tick],
                         edgeTickPoints[index][tick], 2);
    }

    // Recent marker samples render as discrete pixels rather than a line back
    // to center. Older samples simply expire, producing a low-cost dithered
    // motion trail without changing the live marker itself.
    for (uint8_t dot = 0; dot < TRAIL_POINTS; ++dot) {
      trailDots[index][dot] = lv_obj_create(boxes[index]);
      lv_obj_set_size(trailDots[index][dot], TRAIL_DOT_SIZE,
                      TRAIL_DOT_SIZE);
      lv_obj_set_style_border_width(trailDots[index][dot], 0, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(trailDots[index][dot], LV_OPA_COVER,
                              LV_PART_MAIN);
      lv_obj_clear_flag(trailDots[index][dot], LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_flag(trailDots[index][dot], LV_OBJ_FLAG_HIDDEN);
    }

    markers[index] = lv_obj_create(boxes[index]);
    lv_obj_set_size(markers[index], MARKER_SIZE, MARKER_SIZE);
    lv_obj_set_style_border_width(markers[index], 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(markers[index], LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(markers[index], LV_OBJ_FLAG_CLICKABLE);
  }

  void setMarker(uint8_t index, int16_t horizontal, int16_t vertical)
  {
    const coord_t range = (gimbalSize - MARKER_SIZE - 4) / 2;
    const coord_t center = (gimbalSize - MARKER_SIZE) / 2;
    const coord_t x = center + horizontal * range / RESX;
    const coord_t y = center - vertical * range / RESX;
    lv_obj_set_pos(markers[index], x, y);
    const coord_t pointerX =
        index == 0
            ? std::max<coord_t>(PAD_SMALL,
                                boxX[index] - POINTER_SIZE - 3)
            : std::min<coord_t>(width() - PAD_SMALL - POINTER_SIZE,
                                boxX[index] + gimbalSize + 3);
    const coord_t pointerY = boxY[index] + y + MARKER_SIZE / 2 -
                             POINTER_SIZE / 2;
    lv_obj_set_pos(stickPointers[index], pointerX, pointerY);

    const coord_t topPointerWidth = POINTER_SIZE + 1;
    const coord_t topPointerMinX = boxX[index] + 1;
    const coord_t topPointerMaxX =
        boxX[index] + gimbalSize - topPointerWidth - 1;
    const coord_t topPointerX = std::max<coord_t>(
        topPointerMinX,
        std::min<coord_t>(topPointerMaxX,
                          boxX[index] + x + MARKER_SIZE / 2 -
                              POINTER_SIZE / 2));
    const coord_t topPointerY = boxY[index] - POINTER_SIZE - 3;
    lv_obj_set_pos(topPointers[index], topPointerX, topPointerY);
    updateTrail(index, x + MARKER_SIZE / 2, y + MARKER_SIZE / 2);
  }

  void updateTrail(uint8_t index, coord_t x, coord_t y)
  {
    const tmr10ms_t now = get_tmr10ms();
    const bool firstSample = trailSamples[index][0].time == 0;
    const coord_t dx = abs(x - trailSamples[index][0].x);
    const coord_t dy = abs(y - trailSamples[index][0].y);
    if (firstSample ||
        ((tmr10ms_t)(now - lastTrailSample[index]) >= TRAIL_SAMPLE_PERIOD &&
         dx + dy >= TRAIL_MIN_MOVE)) {
      for (int8_t dot = TRAIL_POINTS - 1; dot > 0; --dot)
        trailSamples[index][dot] = trailSamples[index][dot - 1];
      trailSamples[index][0] = {x, y, now};
      lastTrailSample[index] = now;
    }

    for (uint8_t dot = 0; dot < TRAIL_POINTS; ++dot) {
      const TrailSample& sample = trailSamples[index][dot];
      if (sample.time == 0 ||
          (tmr10ms_t)(now - sample.time) > TRAIL_LIFETIME) {
        lv_obj_add_flag(trailDots[index][dot], LV_OBJ_FLAG_HIDDEN);
        continue;
      }
      lv_obj_set_pos(trailDots[index][dot],
                     sample.x - TRAIL_DOT_SIZE / 2,
                     sample.y - TRAIL_DOT_SIZE / 2);
      lv_obj_clear_flag(trailDots[index][dot], LV_OBJ_FLAG_HIDDEN);
    }
  }

  struct TrailSample {
    coord_t x = 0;
    coord_t y = 0;
    tmr10ms_t time = 0;
  };

  coord_t gimbalSize = 0;
  StaticIcon* pilotBackground = nullptr;
  Window* modeBadge = nullptr;
  StaticText* modeLabel = nullptr;
  Window* recordBadge = nullptr;
  StaticText* recordLabel = nullptr;
  uint32_t telemetryStart10ms = 0;
  bool telemetryWasStreaming = false;
  Window* monitorBadge = nullptr;
  StaticText* monitorLabel = nullptr;
  lv_obj_t* boxes[2] = {nullptr};
  lv_obj_t* stickPointers[2] = {nullptr};
  lv_obj_t* topPointers[2] = {nullptr};
  lv_obj_t* crossLines[2][2] = {{nullptr}};
  lv_obj_t* edgeTickLines[2][4] = {{nullptr}};
  lv_obj_t* trailDots[2][TRAIL_POINTS] = {{nullptr}};
  lv_obj_t* markers[2] = {nullptr};
  lv_point_t crossPoints[2][2][2];
  lv_point_t edgeTickPoints[2][4][2];
  bool pointerPointsRight[2] = {true, false};
  coord_t boxX[2] = {0};
  coord_t boxY[2] = {0};
  TrailSample trailSamples[2][TRAIL_POINTS];
  tmr10ms_t lastTrailSample[2] = {0};

  static LAYOUT_VAL_SCALED(MARKER_SIZE, 5)
};

const WidgetOption GimbalControlWidget::options[] = {
    {STR_TEXT_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {STR_BG_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY1_INDEX)},
    {STR_FILL_BACKGROUND, WidgetOption::Bool, true},
    {STR_COLOR, WidgetOption::Color,
     COLOR2FLAGS(COLOR_THEME_PRIMARY2_INDEX)},
    {"FPV mode", WidgetOption::Choice, {1}, {}, {}, nullptr, "",
     {"Analog", "Digital"}},
    {"Angle label", WidgetOption::String, WIDGET_OPTION_VALUE_STRING("")},
    {"Turtle source", WidgetOption::Source, MIXSRC_NONE},
    {"Rescue source", WidgetOption::Source, MIXSRC_NONE},
    {"Beeper source", WidgetOption::Source, MIXSRC_NONE},
    {"Horizon source", WidgetOption::Source, MIXSRC_NONE},
    {"Angle source", WidgetOption::Source, MIXSRC_NONE},
    {"LED source", WidgetOption::Source, MIXSRC_NONE},
    {"Pit mode source", WidgetOption::Source, MIXSRC_NONE},
    {nullptr, WidgetOption::Bool}};

template <class T>
class DedsecWidgetFactory : public WidgetFactory
{
 public:
  DedsecWidgetFactory(const char* name, const WidgetOption* options,
                      const char* displayName) :
      WidgetFactory(name, options, displayName)
  {
  }

  Widget* createNew(Window* parent, const rect_t& rect, int screenNum,
                    int zoneNum) const override
  {
    return new T(this, parent, rect, screenNum, zoneNum);
  }
};

DedsecWidgetFactory<SystemStatusWidget> systemStatusWidget(
    "SysStatus", SystemStatusWidget::options, "System Status");
DedsecWidgetFactory<FlightLogWidget> flightLogWidget(
    "FlightLog", DedsecWindowWidget::commonOptions, "Flight Log");
DedsecWidgetFactory<GpsLocatorWidget> gpsLocatorWidget(
    "GpsLoc", GpsLocatorWidget::options, "GPS Locator");
DedsecWidgetFactory<LastLocationWidget> lastLocationWidget(
    "LastLoc", LastLocationWidget::options, "Last Location");
DedsecWidgetFactory<AttitudeWidget> attitudeWidget(
    "Attitude", AttitudeWidget::options, "Attitude");
DedsecWidgetFactory<LinkAnalyzerWidget> linkAnalyzerWidget(
    "LinkAnal", LinkAnalyzerWidget::options, "Link Analyzer");
DedsecWidgetFactory<GimbalControlWidget> gimbalControlWidget(
    "GimbalCtl", GimbalControlWidget::options, "Gimbal Control");

