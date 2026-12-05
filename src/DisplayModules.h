#ifndef DISPLAY_MODULES_H
#define DISPLAY_MODULES_H

#include <cstdint>
#include <functional>
#include <string>
#include <map>
#include <WString.h>
#include "utils.h"

// Forward declarations
extern MatrixPanel_I2S_DMA *dma_display;
extern float dht_temperature;
extern float dht_humidity;
extern float dht_2_temperature;
extern float dht_2_humidity;
extern uint16_t *GIF_BUFFER;
extern volatile bool SLEEP_CLOCK;
extern volatile bool ANIM_DISABLE;
extern std::map<String, uint8_t> date_colors;
extern SemaphoreHandle_t dht_mutex;
extern SemaphoreHandle_t calendar_mutex;
extern uint16_t myBLACK, myWHITE, myRED, myGREEN, myBLUE, myGRAY, myLightGRAY, myDarkRED, myDarkBLUE, myOrange;
extern const uint16_t calendar_color(int index);
extern String get_current_frame_safe();

// Simple hash function for Arduino String
inline uint32_t simple_string_hash(const String &str)
{
	uint32_t hash = 5381;
	const char *s = str.c_str();
	int c;
	while ((c = *s++))
	{
		hash = ((hash << 5) + hash) + c;
	}
	return hash;
}

struct cached_info
{
	uint32_t micros;
	unsigned long millis;
	tm timeinfo;
};

/**
 * Base class for display modules with damage detection
 */
class DisplayModule
{
protected:
	uint32_t last_hash;
	bool is_damaged;

public:
	DisplayModule() : last_hash(0), is_damaged(true) {}
	virtual ~DisplayModule() = default;
	virtual bool should_refresh() const { return true; }

	/**
	 * Draw the module on the display
	 */
	virtual void draw(cached_info) = 0;

	/**
	 * Compute a hash of the module's current state
	 * This is used to detect if the module needs to be redrawn
	 */
	virtual uint32_t hash() = 0;

	/**
	 * Check if the module's state has changed (is damaged)
	 * Returns true if the state changed
	 */
	bool check_damage()
	{
		uint32_t current_hash = hash();
		is_damaged = (current_hash != last_hash);
		if (is_damaged)
		{
			last_hash = current_hash;
		}
		return is_damaged;
	}

	bool is_damaged_internal() const
	{
		return is_damaged;
	}

	void mark_damaged()
	{
		is_damaged = true;
	}

	uint32_t get_last_hash() const
	{
		return last_hash;
	}

	void set_last_hash(uint32_t hash)
	{
		last_hash = hash;
	}

	/**
	 * Virtual method for modules to perform pre-frame updates
	 * Override in derived classes if needed
	 */
	virtual void pre_frame_update()
	{
		// Default: do nothing
	}
};

/**
 * Temperature and humidity sensor module
 */
class TempHumidityModule : public DisplayModule
{
private:
	float cached_temp;
	float cached_hum;

public:
	TempHumidityModule() : cached_temp(-99), cached_hum(-99) {}

	void draw(cached_info) override;
	uint32_t hash() override;
};

/**
 * Clock display module (time and date)
 */
class ClockModule : public DisplayModule
{
private:
	int cached_hour;
	int cached_minute;
	int cached_second;
	int cached_mday;
	int cached_mon;
	int cached_wday;
	struct tm cached_timeinfo;

public:
	ClockModule() : cached_hour(-1), cached_minute(-1), cached_second(-1),
						 cached_mday(-1), cached_mon(-1), cached_wday(-1) {}

	void draw(cached_info) override;
	uint32_t hash() override;
	void update_time();
};

/**
 * FPS and RAM usage module
 */
class FpsRamModule : public DisplayModule
{
private:
	uint32_t cached_fps;
	float cached_ram_percent;
	float cached_psram_percent;

public:
	FpsRamModule() : cached_fps(0), cached_ram_percent(0), cached_psram_percent(0) {}

	void draw(cached_info) override;
	uint32_t hash() override;
};

/**
 * Calendar display module
 */
class CalendarModule : public DisplayModule
{
private:
	int cached_year;
	int cached_month;
	int cached_day;
	size_t cached_colors_hash;

public:
	CalendarModule() : cached_year(-1), cached_month(-1), cached_day(-1), cached_colors_hash(0) {}

	void draw(cached_info) override;
	uint32_t hash() override;
};

/**
 * Year progress bar module
 */
class YearProgressModule : public DisplayModule
{
private:
	int cached_year;
	int cached_doy;

public:
	YearProgressModule() : cached_year(-1), cached_doy(-1) {}

	void draw(cached_info) override;
	uint32_t hash() override;
};

/**
 * GIF animation module
 */
class GifModule : public DisplayModule
{
private:
	String cached_frame;
	bool cached_anim_disabled;

public:
	GifModule() : cached_frame(""), cached_anim_disabled(false) {}
	bool should_refresh() const override { return false; }

	void draw(cached_info) override;
	uint32_t hash() override;
};

/**
 * Status indicators module (WiFi, DNS, etc)
 */
class StatusModule : public DisplayModule
{
private:
	bool cached_wifi_connected;
	bool cached_mqtt_connected;
	bool cached_ping_primary;
	bool cached_ping_secondary;
	bool cached_dns_status;

public:
	StatusModule() : cached_wifi_connected(false), cached_mqtt_connected(false),
						  cached_ping_primary(false), cached_ping_secondary(false),
						  cached_dns_status(false) {}

	void draw(cached_info) override;
	uint32_t hash() override;
};

#endif // DISPLAY_MODULES_H
