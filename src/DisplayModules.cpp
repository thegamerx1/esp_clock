#include "DisplayModules.h"
#include <Fonts/TomThumb.h>
#include <Fonts/FreeSerifBold12pt7b.h>
#include "DisplayManager.h"

// ============================================================================
// TempHumidityModule
// ============================================================================

void TempHumidityModule::draw(cached_info cache)
{
    if (xSemaphoreTake(dht_mutex, pdMS_TO_TICKS(10)) == pdTRUE)
    {
        float temp_sum = 0;
        float hum_sum = 0;
        int count = 0;
        struct SensorVals
        {
            float t;
            float h;
        };
        SensorVals sensors[] = {
            {dht_2_temperature, dht_2_humidity},
            {dht_temperature, dht_humidity}};

        for (int i = 0; i < 2; i++)
        {
            if (sensor_valid(sensors[i].t, sensors[i].h))
            {
                temp_sum += sensors[i].t;
                hum_sum += sensors[i].h;
                count++;
            }
        }

        if (count > 0)
        {
            dma_display->setCursor(1, 6);

            int temp = round_float(temp_sum / count);
            int hum = round_float(hum_sum / count);

            dma_display->setTextColor(myWHITE);
            dma_display->print("T");
            dma_display->setTextColor(myRED);
            dma_display->printf("%02dC", temp);

            dma_display->setTextColor(myWHITE);
            dma_display->print("H");
            dma_display->setTextColor(myBLUE);
            dma_display->printf("%02d%%\n", hum);
        }
        xSemaphoreGive(dht_mutex);
    }
}

uint32_t TempHumidityModule::hash()
{
    float temp_sum = 0;
    float hum_sum = 0;
    int count = 0;

    if (xSemaphoreTake(dht_mutex, pdMS_TO_TICKS(10)) == pdTRUE)
    {
        struct SensorVals
        {
            float t;
            float h;
        };
        SensorVals sensors[] = {
            {dht_2_temperature, dht_2_humidity},
            {dht_temperature, dht_humidity}};

        for (int i = 0; i < 2; i++)
        {
            if (sensor_valid(sensors[i].t, sensors[i].h))
            {
                temp_sum += sensors[i].t;
                hum_sum += sensors[i].h;
                count++;
            }
        }
        xSemaphoreGive(dht_mutex);
    }

    if (count > 0)
    {
        int temp = round_float(temp_sum / count);
        int hum = round_float(hum_sum / count);
        return ((uint32_t)temp << 16) | (uint32_t)hum;
    }
    return 0;
}

// ============================================================================
// ClockModule
// ============================================================================

void ClockModule::draw(cached_info cache)
{
    char buf[9];
    strftime(buf, sizeof(buf), "%H:%M:%S", &cache.timeinfo);
    String time = String(buf);

    dma_display->setFont(&FreeSerifBold12pt7b);
    dma_display->setTextSize(1);
    dma_display->setCursor(4, 29);

    if (SLEEP_CLOCK)
    {
        dma_display->setTextColor(myLightGRAY);
        dma_display->print(time.substring(0, 5));
    }
    else
    {
        dma_display->setTextColor(myWHITE);
        dma_display->print(time.substring(0, 5));
        dma_display->setTextColor(myGRAY);
        dma_display->setCursor(20, 29 + 17);
        dma_display->print(time.substring(6, 9));
        dma_display->setTextColor(myWHITE);
    }

    dma_display->setFont(&TomThumb);
    dma_display->setCursor(2, 29 - 16);
    dma_display->printf("%s, %d %s\n", DAYS[(cache.timeinfo.tm_wday + 6) % 7], cache.timeinfo.tm_mday, MONTHS[cache.timeinfo.tm_mon]);
}

uint32_t ClockModule::hash()
{
    struct tm timeinfo;
    getLocalTime(&timeinfo, 100);

    // Hash includes hour, minute, second, and day (month changes are rare)
    uint32_t h = ((timeinfo.tm_hour & 0xFF) << 24) |
                 ((timeinfo.tm_min & 0xFF) << 16) |
                 ((timeinfo.tm_sec & 0xFF) << 8) |
                 (timeinfo.tm_mday & 0xFF);

    return h;
}

// ============================================================================
// FpsRamModule
// ============================================================================

void FpsRamModule::draw(cached_info cache)
{
    dma_display->setCursor(33, 63);
    dma_display->setTextSize(1);
    dma_display->setTextColor(myGRAY);
    uint32_t freeHeap = ESP.getFreeHeap();
    uint32_t totalHeap = ESP.getHeapSize();
    float freePercent = 100.0 - ((freeHeap * 100.0) / totalHeap);
    freeHeap = ESP.getFreePsram();
    totalHeap = ESP.getPsramSize();
    float psfreePercent = 100.0 - ((freeHeap * 100.0) / totalHeap);

    dma_display->setTextColor(myWHITE);
    dma_display->print("R");
    dma_display->setTextColor(myGRAY);
    dma_display->printf("%2.f%%", freePercent);
    dma_display->setTextColor(myWHITE);
    dma_display->print("P");
    dma_display->setTextColor(myGRAY);
    dma_display->printf("%2.f%%\n", psfreePercent);
}

uint32_t FpsRamModule::hash()
{
    uint32_t freeHeap = ESP.getFreeHeap();
    uint32_t totalHeap = ESP.getHeapSize();
    float freePercent = 100.0 - ((freeHeap * 100.0) / totalHeap);
    freeHeap = ESP.getFreePsram();
    totalHeap = ESP.getPsramSize();
    float psfreePercent = 100.0 - ((freeHeap * 100.0) / totalHeap);

    // Hash at 1% resolution
    return (((uint32_t)freePercent & 0xFF) << 8) | ((uint32_t)psfreePercent & 0xFF);
}

// ============================================================================
// CalendarModule
// ============================================================================

void CalendarModule::draw(cached_info cache)
{
    static bool blinkState = false;
    static unsigned long lastBlink = 0;
    const unsigned long blinkInterval = 1000;

    struct tm timeinfo;
    getLocalTime(&timeinfo, 100);

    dma_display->setCursor(64, 0);

    int current_year = timeinfo.tm_year + 1900;
    int current_month = timeinfo.tm_mon + 1;
    int current_day = timeinfo.tm_mday;

    int prev_month = current_month - 1;
    int prev_year = current_year;
    if (prev_month < 1)
    {
        prev_month = 12;
        prev_year = current_year - 1;
    }

    int next_month = current_month + 1;
    int next_year = current_year;
    if (next_month > 12)
    {
        next_month = 1;
        next_year = current_year + 1;
    }

    int current_days = days_in_month(current_year, current_month);
    int prev_days = days_in_month(prev_year, prev_month);
    int start_weekday = first_weekday_of_month(current_year, current_month);

    dma_display->setTextSize(1);

    if (!SLEEP_CLOCK)
    {
        for (int i = 0; i < 7; i++)
        {
            int x = 64 + i * 9;
            dma_display->setTextColor(myWHITE);
            dma_display->setCursor(x + 1, 0 + 6);
            char c[3] = {DAYS[i][0], DAYS[i][1], '\0'};
            dma_display->print(c);
        }
        dma_display->drawFastHLine(64, 0 + 6, 64 - 1, myWHITE);
    }

    int total_cells = 42;
    xSemaphoreTake(calendar_mutex, portMAX_DELAY);

    for (int cell = 0; cell < total_cells; cell++)
    {
        int row = cell / 7 + 1;
        int col = cell % 7;

        int x = 64 + col * 9;
        int y = 0 + row * 8;

        int display_day;
        int display_year;
        int display_month;
        bool is_current_month = false;
        bool is_prev_month = false;
        bool is_passed = false;
        bool is_next_month = false;

        if (cell < start_weekday)
        {
            display_day = prev_days - start_weekday + cell + 1;
            display_year = prev_year;
            display_month = prev_month;
            is_prev_month = true;
        }
        else if (cell < start_weekday + current_days)
        {
            display_day = cell - start_weekday + 1;
            display_year = current_year;
            display_month = current_month;
            is_current_month = true;
            is_passed = current_day > display_day;
        }
        else
        {
            display_day = cell - start_weekday - current_days + 1;
            display_year = next_year;
            display_month = next_month;
            is_next_month = true;
        }

        String date_str = String(display_year) + "-" +
                          String(display_month < 10 ? "0" : "") + String(display_month) + "-" +
                          String(display_day < 10 ? "0" : "") + String(display_day);

        dma_display->setCursor(x + 1, y + 6);

        uint16_t textColor = myWHITE;
        auto it = date_colors.find(date_str);
        bool hasCalendarColor = (it != date_colors.end());

        if (hasCalendarColor)
        {
            uint16_t bg_color = calendar_color(it->second);
            if (SLEEP_CLOCK)
            {
                bg_color = brightenDown(bg_color);
                dma_display->drawRect(x, y, 9, 8 - 1, bg_color);
            }
            else
            {
                dma_display->fillRect(x, y, 9, 8 - 1, bg_color);
                textColor = useBlackText(bg_color) ? myBLACK : myWHITE;
            }
        }

        bool is_today = false;

        uint crosshair_y0 = y - 1;
        uint crosshair_y1 = y + 8 - 1;
        uint crosshair_x1 = x + 9 - 1;
        if (is_current_month && display_day == current_day)
        {
            is_today = true;
            unsigned long now = millis();
            if (now - lastBlink >= blinkInterval)
            {
                blinkState = !blinkState;
                lastBlink = now;
            }

            uint16_t color = blinkState ? myLightGRAY : myGRAY;

            dma_display->drawRoundRect(x, crosshair_y0, 9, 8 + 1, 0, myWHITE);
            dma_display->drawFastHLine(x + 1, crosshair_y0, 3, color);
            dma_display->drawFastHLine(crosshair_x1 - 3, crosshair_y0, 3, color);
            dma_display->drawFastVLine(x, crosshair_y0 + 1, 3, color);
            dma_display->drawFastVLine(crosshair_x1, crosshair_y0 + 1, 3, color);

            dma_display->drawFastHLine(x + 1, crosshair_y1, 3, color);
            dma_display->drawFastHLine(crosshair_x1 - 3, crosshair_y1, 3, color);
            dma_display->drawFastVLine(x, crosshair_y1 - 3, 3, color);
            dma_display->drawFastVLine(crosshair_x1, crosshair_y1 - 3, 3, color);
        }

        if (is_prev_month || is_next_month)
        {
            if (hasCalendarColor)
            {
                dma_display->setTextColor(textColor);
            }
            else
            {
                dma_display->setTextColor(myGRAY);
            }
        }
        else
        {
            dma_display->setTextColor(textColor);
        }

        if (is_prev_month || is_passed)
        {
            dma_display->drawLine(x, crosshair_y0, crosshair_x1, crosshair_y1 - 1, myRED);
        }
        dma_display->printf("%2d", display_day);
    }

    xSemaphoreGive(calendar_mutex);
}

uint32_t CalendarModule::hash()
{
    struct tm timeinfo;
    getLocalTime(&timeinfo, 100);

    int year = timeinfo.tm_year + 1900;
    int month = timeinfo.tm_mon + 1;
    int day = timeinfo.tm_mday;

    // Hash calendar_mutex state
    size_t colors_hash = date_colors.size() * 31;
    for (auto &p : date_colors)
    {
        colors_hash ^= simple_string_hash(p.first) + 0x9e3779b9 + (colors_hash << 6) + (colors_hash >> 2);
    }

    return ((year & 0xFFF) << 20) | ((month & 0xF) << 16) | ((day & 0x1F) << 11) | (colors_hash & 0x7FF);
}

// ============================================================================
// YearProgressModule
// ============================================================================

void YearProgressModule::draw(cached_info cache)
{
    int year = cache.timeinfo.tm_year + 1900;
    int month = cache.timeinfo.tm_mon + 1;
    int day = cache.timeinfo.tm_mday;

    int mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    int leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
    if (leap)
        mdays[1] = 29;

    int doy = 0;
    for (int i = 0; i < month - 1; i++)
        doy += mdays[i];
    doy += day - 1;

    int total_days = leap ? 366 : 365;
    double percent = (double)doy / (double)(total_days - 1) * 100.0;

    dma_display->setTextColor(myWHITE);
    dma_display->setCursor(65, 56 + 5);
    dma_display->printf("%d%% %d", (int)percent, year);

    dma_display->fillRect(65, 56 + 6, (int)((percent / 100.0) * 61), 2, myWHITE);
    dma_display->drawLine(65 - 1, 56 + 6, 65 - 1, 56 + 7, myWHITE);
    dma_display->drawLine(65 + 62, 56, 65 + 62, 56 + 8, myWHITE);
    dma_display->drawLine(65 + 32, 56, 65 + 61, 56, myWHITE);
    int progress_px = (int)((percent / 100.0) * 61);

    if (progress_px > 32)
    {
        dma_display->fillRect(
            65 + 32,
            56 + 1,
            progress_px - 32,
            7,
            myWHITE);
    }
}

uint32_t YearProgressModule::hash()
{
    struct tm timeinfo;
    getLocalTime(&timeinfo, 100);
    int year = timeinfo.tm_year + 1900;
    int month = timeinfo.tm_mon + 1;
    int day = timeinfo.tm_mday;

    int mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    int leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
    if (leap)
        mdays[1] = 29;

    int doy = 0;
    for (int i = 0; i < month - 1; i++)
        doy += mdays[i];
    doy += day - 1;

    int total_days = leap ? 366 : 365;
    double percent = (double)doy / (double)(total_days - 1) * 100.0;

    return ((year & 0xFFF) << 10) | ((int)percent & 0x3FF);
}

// ============================================================================
// GifModule
// ============================================================================

void GifModule::draw(cached_info cache)
{
    if (ANIM_DISABLE || !GIF_BUFFER || SLEEP_CLOCK)
    {
        return;
    }

    dma_display->drawRGBBitmap(64 * 2, 0, GIF_BUFFER, 64, 64);
}

uint32_t GifModule::hash()
{
    // String frame = get_current_frame_safe();
    // bool anim_disabled = ANIM_DISABLE;

    // // Simple hash based on frame name and animation state
    // uint32_t h = simple_string_hash(frame) ^ (anim_disabled ? 0xDEADBEEF : 0);
    // return h;
    return ANIM_DISABLE + 1;
}

// ============================================================================
// StatusModule
// ============================================================================

extern bool status_pingprimary;
extern bool status_pingsecondary;
extern bool status_dns;
extern volatile bool WIFI_CONNECTED;
extern volatile bool mqtt_connected_state;

void StatusModule::draw(cached_info cache)
{
    uint16_t wifistatus = mqtt_connected_state ? myGREEN : (WIFI_CONNECTED ? myOrange : myRED);
    dma_display->fillRect(58, 1, 5, 5, wifistatus);

    uint16_t dnsstatus = myRED;
    if (status_pingprimary || status_pingsecondary)
        dnsstatus = myOrange;
    if (status_pingprimary && status_pingsecondary)
        dnsstatus = myGREEN;

    dma_display->fillTriangle(
        58 - 6, 1 + 4,
        58 - 6 + 4, 1 + 4,
        58 - 6 + 2, 1,
        dnsstatus);

    uint16_t dnsstatus2 = status_dns ? myGREEN : myRED;
    dma_display->fillCircle(58 - 6 - 4, 1 + 2, 2, dnsstatus2);
}

uint32_t StatusModule::hash()
{
    uint16_t wifistatus = mqtt_connected_state ? myGREEN : (WIFI_CONNECTED ? myOrange : myRED);
    uint16_t dnsstatus = myRED;
    if (status_pingprimary || status_pingsecondary)
        dnsstatus = myOrange;
    if (status_pingprimary && status_pingsecondary)
        dnsstatus = myGREEN;
    uint16_t dnsstatus2 = status_dns ? myGREEN : myRED;

    return (wifistatus << 16) | (dnsstatus << 8) | dnsstatus2;
}
