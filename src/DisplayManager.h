#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include "DisplayModules.h"
#include <vector>
#include <utils.h>
#include <optional>

// Enable/disable profiling of module execution times
#define DEBUG_PROFILE_MODULES 0
// Enable/disable individual modules at compile time
#define ENABLE_TEMP_HUMIDITY_MODULE 1
#define ENABLE_CLOCK_MODULE 1
#define ENABLE_FPS_RAM_MODULE 1
#define ENABLE_CALENDAR_MODULE 1
#define ENABLE_YEAR_PROGRESS_MODULE 1
#define ENABLE_GIF_MODULE 1
#define ENABLE_STATUS_MODULE 1
/**
 * Manages all display modules and the damage detection system
 * Only redraws when modules are damaged and handles clearScreen/flipDMABuffer
 */
class DisplayManager
{
private:
	bool has_any_damage;
	bool fps_counter_enabled;
	bool clear_display;
	uint32_t last_fps_time;
	int frame_count;
	int current_fps;
	uint32_t total_frame_time;
	uint32_t last_profile_time;
	std::vector<DisplayModule *> modules; // Non-owning pointers to modules

public:
#if ENABLE_TEMP_HUMIDITY_MODULE
	TempHumidityModule temp_humidity_module;
#endif
#if ENABLE_CLOCK_MODULE
	ClockModule clock_module;
#endif
#if ENABLE_FPS_RAM_MODULE
	FpsRamModule fps_ram_module;
#endif
#if ENABLE_CALENDAR_MODULE
	CalendarModule calendar_module;
#endif
#if ENABLE_YEAR_PROGRESS_MODULE
	YearProgressModule year_progress_module;
#endif
#if ENABLE_GIF_MODULE
	GifModule gif_module;
#endif
#if ENABLE_STATUS_MODULE
	StatusModule status_module;
#endif
	DisplayManager() : has_any_damage(true), fps_counter_enabled(true),
							 last_fps_time(0), frame_count(0), current_fps(0),
							 total_frame_time(0), last_profile_time(0)
	{
// Add enabled modules to the non-owning pointers vector
#if ENABLE_CLOCK_MODULE
		modules.push_back(&clock_module);
#endif
#if ENABLE_TEMP_HUMIDITY_MODULE
		modules.push_back(&temp_humidity_module);
#endif
#if ENABLE_FPS_RAM_MODULE
		modules.push_back(&fps_ram_module);
#endif
#if ENABLE_CALENDAR_MODULE
		modules.push_back(&calendar_module);
#endif
#if ENABLE_YEAR_PROGRESS_MODULE
		modules.push_back(&year_progress_module);
#endif
#if ENABLE_STATUS_MODULE
		modules.push_back(&status_module);
#endif
#if ENABLE_GIF_MODULE
		modules.push_back(&gif_module);
#endif
	}

	/**
	 * Check damage for all modules
	 * Returns true if any module has damage
	 */
	bool check_all_damage()
	{
		has_any_damage = false;
		clear_display = false;
		for (size_t i = 0; i < modules.size(); i++)
		{
			auto &module = modules[i];

			// Call pre-frame update if module needs it
			module->pre_frame_update();

			uint32_t hash_start = micros();
			uint32_t current_hash = module->hash();
			uint32_t hash_time = micros() - hash_start;

#if DEBUG_PROFILE_MODULES
			if (hash_time > 1000)
				printf("Module %d hash: %lu µs\n", i, hash_time);
#endif

			bool is_damaged = module->check_damage();
			if (is_damaged)
			{
				has_any_damage = true;
				if (!clear_display)
				{
					clear_display = module->should_refresh();
				}

#if DEBUG_PROFILE_MODULES
				printf("Module %d DAMAGED SCREEN %d\n", i, module->should_refresh());
#endif
			}
		}
		return has_any_damage;
	}

	/**
	 * Update FPS counter
	 */
	void update_fps()
	{
		frame_count++;
		uint32_t now = millis();
		if (now - last_fps_time >= 1000)
		{
			current_fps = frame_count;
			frame_count = 0;
			last_fps_time = now;
		}
	}

	/**
	 * Draw all modules and handle screen updates
	 * Optimized to only clear screen and flip buffer if damage detected
	 */
	bool draw_all()
	{
		uint32_t frame_start = micros();

		// Update FPS counter
		cached_info cache = {.micros = frame_start, .millis = millis()};

		update_fps();

		// Check damage for all modules
		// #if DEBUG_PROFILE_MODULES
		// 		printf("=== Frame Start ===\n");
		// #endif

		if (!check_all_damage())
		{
			// No damage, skip drawing
			// #if DEBUG_PROFILE_MODULES
			// 			printf("No damage detected, skipping render\n");
			// #endif
			return 0;
		}
		getLocalTime(&cache.timeinfo, 100);

		// Clear screen only if there's damage
		dma_display->setTextSize(1);
		if (clear_display)
		{
			// dma_display->clearScreen();
			dma_display->fillRect(0, 0, 64 * 2, 64 * 2, myBLACK);
		}
		// Draw all modules with profiling
		for (size_t i = 0; i < modules.size(); i++)
		{
			auto &module = modules[i];

			if (clear_display || module->is_damaged_internal())
			{
				uint32_t draw_start = micros();
				module->draw(cache);
				uint32_t draw_time = micros() - draw_start;

#if DEBUG_PROFILE_MODULES
				if (draw_time > 1000)
					printf("Module %d draw: %lu µs\n", i, draw_time);
#endif
			}
		}

		// Draw FPS counter
		if (clear_display)
			draw_fps_counter();

		uint32_t frame_end = micros();
		total_frame_time = frame_end - frame_start;

#if DEBUG_PROFILE_MODULES
		printf("Total frame: %lu µs\n", total_frame_time);
#endif

		// Flip buffer only if there's damage
		// dma_display->flipDMABuffer();
		return 1;
	}

	/**
	 * Force redraw of all modules
	 */
	void force_redraw()
	{
		for (auto &module : modules)
		{
			module->mark_damaged();
		}
		has_any_damage = true;
		clear_display = true;
	}

private:
	/**
	 * Draw the FPS counter
	 */
	void draw_fps_counter()
	{
		if (!fps_counter_enabled)
			return;

		dma_display->setCursor(1, 63);
		dma_display->setTextColor(myWHITE);
		dma_display->print("FPS");
		dma_display->setTextColor(myGRAY);
		dma_display->printf("%d", current_fps);
	}
};

#endif // DISPLAY_MANAGER_H
