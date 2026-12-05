#include "secrets.h"
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <ArduinoOTA.h>
#include <WiFiClientSecure.h>
#include <Fonts/TomThumb.h>
#include <Fonts/FreeSerifBold12pt7b.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <AnimatedGIF.h>
#include <ESP32Ping.h>
#include "Arduino.h"
#include "time.h"
#include <esp_system.h>
#include <map>
#include <vector>
#include <String.h>
#include "esp_pm.h"
#include "esp_wifi.h"
#include "utils.h"
#include <mutex>
#include <queue>
#include <atomic>
#include "DisplayManager.h"
#include "DisplayModules.h"

#define MAX_TASKS 6

// ---- PANEL CONFIG ----
#define ENABLE_OTA 0
#define ENABLE_GIFS 1
#define ENABLE_MQTT 1
#define ENABLE_NTP 1
#define PANEL_RES_X 64
#define PANEL_RES_Y 64
#define PANEL_CHAIN 3

#define PANEL_DUAL PANEL_CHAIN >= 2
#define PANEL_TRIPLE PANEL_CHAIN >= 3

#define DEFAULT_BRIGHTNESS 5
#define R1_PIN 4
#define G1_PIN 5
#define B1_PIN 6
#define R2_PIN 7
#define G2_PIN 15
#define B2_PIN 16
#define A_PIN 18
#define B_PIN 8
#define C_PIN 3
#define D_PIN 42
#define E_PIN 38
#define LAT_PIN 40
#define OE_PIN 2
#define CLK_PIN 41
#define FRAME_COUNT 32

// #define FRAME_SIZE (PANEL_RES_X * PANEL_RES_Y)
// #define FRAME_BYTES (FRAME_SIZE * 2)
const int maxGifDuration = 30000; // ms, max GIF duration
int LOADED_ANIMATIONS = 0;
int played_gif = 0;
std::map<String, std::vector<Frame>> PANEL_FRAMES;
String currentFrame = "pharmacy";

MatrixPanel_I2S_DMA *dma_display = nullptr;
uint16_t *GIF_BUFFER;
uint16_t gif_index;
uint8_t PANEL_BRIGHTNESS;
uint8_t LAST_PANEL_BRIGHTNESS;
std::atomic_bool WIFI_CONNECTED{false};
std::atomic_bool WIFI_GOT_IP_PENDING{false};
std::atomic_bool WIFI_DISCONNECTED_PENDING{false};
std::atomic_bool WIFI_RETRY_PENDING{false};
std::atomic<uint8_t> WIFI_LAST_DISCONNECT_REASON{0};
volatile bool POWER_MODE = true;
volatile bool POWER_SAVING = false;
volatile bool OTA_UPDATING = false;
bool activate_power_save_fn = false;

AnimatedGIF gif;

const char *mqtt_topic_brightness = "home/esp1/brightness";
const char *mqtt_topic_animation = "home/esp1/animation";
const char *mqtt_topic_power = "home/esp1/power";
const char *mqtt_topic_sleep_mode = "home/esp1/sleep_mode";
const char *mqtt_topic_animonly = "home/esp1/animonly";
const char *mqtt_topic_ledmode = "home/esp1/ledmode";
const char *mqtt_topic_ledcolor = "home/esp1/ledcolor";
const char *mqtt_topic_disable_anims = "home/esp1/animdisable";
const char *mqtt_topic_calendar = "home/esp1/calendar";
const char *mqtt_topic_dht = "home/esp1/dht22";
const char *mqtt_topic_dht_2 = "home/rpi_dht22/sensor";
const char *mqtt_topic_log = "home/esp1/log";

std::map<String, uint8_t> date_colors;

volatile bool ANIM_DISABLE = false;
volatile bool ANIM_ONLY_MODE = false;
volatile bool LED_ONLY_MODE = false;
volatile bool SLEEP_CLOCK = false;
uint16_t LED_ONLY_COLOR;

SemaphoreHandle_t dht_mutex;
SemaphoreHandle_t calendar_mutex;
SemaphoreHandle_t frame_mutex;

float dht_temperature = -99;
float dht_humidity = -99;
float dht_2_temperature = -99;
float dht_2_humidity = -99;

WiFiClientSecure espClient;
PubSubClient mqttclient(espClient);
TaskHandle_t task_handles[MAX_TASKS] = {NULL};

uint16_t myBLACK, myWHITE, myRED, myGREEN, myBLUE, myGRAY, myLightGRAY, myDarkRED, myDarkBLUE, myOrange;

std::atomic_bool mqtt_ready{false};
std::atomic_bool mqtt_connected_state{false};

DisplayManager *display_manager = new DisplayManager();

enum MqttCmdType : uint8_t
{
  MQTT_CMD_PUBLISH = 0
};

struct MqttCmd
{
  MqttCmdType type;
  char topic[128];
  char payload[512];
  bool retained;
};

QueueHandle_t mqtt_queue = nullptr;

static bool mqtt_enqueue_publish(const char *topic, const char *payload, bool retained = false, TickType_t wait_ticks = 0)
{
  if (!mqtt_queue || !topic || !payload)
  {
    return false;
  }

  MqttCmd cmd{};
  cmd.type = MQTT_CMD_PUBLISH;
  snprintf(cmd.topic, sizeof(cmd.topic), "%s", topic);
  snprintf(cmd.payload, sizeof(cmd.payload), "%s", payload);
  cmd.retained = retained;

  return xQueueSend(mqtt_queue, &cmd, wait_ticks) == pdPASS;
}

static void set_current_frame_safe(const String &frame)
{
  xSemaphoreTake(frame_mutex, portMAX_DELAY);
  currentFrame = frame;
  xSemaphoreGive(frame_mutex);
}

String get_current_frame_safe()
{
  xSemaphoreTake(frame_mutex, portMAX_DELAY);
  String frame = currentFrame;
  xSemaphoreGive(frame_mutex);
  return frame;
}

const uint16_t calendar_color(int index)
{
  switch (index)
  {

  case 1:
    return myDarkBLUE;
  case 2:
    return myDarkRED;
  case 3:
    return myOrange;
  default:
    return myRED;
  }
}

void set_palette(bool night)
{
  if (night)
  {
    myBLACK = dma_display->color565(0, 0, 0);
    myWHITE = dma_display->color565(40, 40, 40);
    myGRAY = myWHITE;
    myLightGRAY = myWHITE;
    myRED = dma_display->color565(40, 5, 0);
    myGREEN = dma_display->color565(0, 40, 0);
    myBLUE = dma_display->color565(5, 40, 40);
    // Calendar colors
    myDarkRED = dma_display->color565(50, 0, 0);
    myOrange = dma_display->color565(80, 50, 10);
    myDarkBLUE = dma_display->color565(10, 15, 40);
  }
  else
  {
    myBLACK = dma_display->color565(0, 0, 0);
    myWHITE = dma_display->color565(255, 255, 255);
    myGRAY = dma_display->color565(128, 128, 128);
    myLightGRAY = dma_display->color565(50, 50, 50);
    myRED = dma_display->color565(242, 0, 0);
    myGREEN = dma_display->color565(0, 255, 0);
    myBLUE = dma_display->color565(60, 150, 255);
    // Calendar colors
    myDarkRED = dma_display->color565(181, 0, 0);
    myOrange = dma_display->color565(247, 165, 42);
    myDarkBLUE = dma_display->color565(24, 57, 154);
  }
}

std::queue<std::string> message_queue;
std::mutex queue_mutex;
bool publish_task_running = false;

void log_task(void *pvParameters)
{
  publish_task_running = true;
  while (publish_task_running)
  {
    while (!mqtt_ready.load())
    {
      vTaskDelay(pdMS_TO_TICKS(500));
    }
    // Check if there are messages to publish
    std::string message;
    bool has_message = false;

    {
      std::lock_guard<std::mutex> lock(queue_mutex);
      if (!message_queue.empty())
      {
        message = message_queue.front();
        message_queue.pop();
        has_message = true;
      }
    }

    if (has_message)
    {
      if (!mqtt_enqueue_publish(mqtt_topic_log, message.c_str(), false, pdMS_TO_TICKS(20)))
      {
        vTaskDelay(pdMS_TO_TICKS(200));
      }
      else
      {
        vTaskDelay(pdMS_TO_TICKS(100));
      }
    }
    else
    {
      // No messages, wait a bit before checking again
      vTaskDelay(pdMS_TO_TICKS(200));
    }
  }
}

void log_boot_message(const char *tag, const char *format, ...)
{
  char buffer[512];
  int len = snprintf(buffer, sizeof(buffer), "%s: ", tag);
  if (len < 0 || len >= (int)sizeof(buffer))
    return;

  va_list args;
  va_start(args, format);
  vsnprintf(buffer + len, sizeof(buffer) - len, format, args);
  va_end(args);

  printf("%s\n", buffer);

  std::lock_guard<std::mutex> lock(queue_mutex);
  if (message_queue.size() < 50)
  {
    std::string str(buffer);
    if (str.length() > 100)
      str = str.substr(0, 100);
    message_queue.push(str);
  }
}

void loadGifsFromDir(File dir)
{
  while (true)
  {
    File file = dir.openNextFile();
    if (!file)
      break;

    String path = String(file.path()); // e.g. "/cat/image1.gif"
    if (file.isDirectory())
    {
      log_boot_message("GIF", "Skipping recursion: %s", path.c_str());
      // loadGifsFromDir(file);
      continue;
    }

    // Extract category from path: /category/filename.gif
    int firstSlash = path.indexOf('/', 0); // always 0
    int secondSlash = path.indexOf('/', firstSlash + 1);
    String category;
    if (secondSlash != -1)
    {
      category = path.substring(firstSlash + 1, secondSlash);
    }
    else
    {
      log_boot_message("GIF", "Invalid file (no category): %s", path.c_str());
      continue;
    }

    size_t size = file.size();
    if (size == 0)
    {
      log_boot_message("GIF", "Skipping empty file: %s", path.c_str());
      continue;
    }

    uint8_t *buf = (uint8_t *)ps_malloc(size);
    if (!buf)
    {
      log_boot_message("GIF", "ps_malloc failed for file: %s", path.c_str());
      file.close();
      return;
    }

    file.read(buf, size);
    file.close();

    Frame frame;
    frame.data = buf;
    frame.size = size;

    PANEL_FRAMES[category].push_back(frame);
    LOADED_ANIMATIONS++;

    // log_boot_message("GIF", "Loaded: %s (%d bytes)", path.c_str(), size);
  }
}

void loadGifsByCategory()
{
  File root = LittleFS.open("/");
  if (!root || !root.isDirectory())
  {
    log_boot_message("GIF", "Failed to open root or not a directory");
    return;
  }

  while (true)
  {
    File folder = root.openNextFile();
    if (!folder)
      break;
    loadGifsFromDir(folder);
  }
}

bool status_pingprimary = false;
bool status_pingsecondary = false;
bool status_dns = false;

static void wifi_event_handler(WiFiEvent_t event, WiFiEventInfo_t info)
{
  // Keep the Wi-Fi event callback short and non-blocking. Arduino-ESP32
  // invokes it from a separate FreeRTOS task.
  switch (event)
  {
  case ARDUINO_EVENT_WIFI_STA_GOT_IP:
    WIFI_CONNECTED.store(true);
    WIFI_RETRY_PENDING.store(false);
    WIFI_GOT_IP_PENDING.store(true);
    break;

  case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
    WIFI_CONNECTED.store(false);
    WIFI_LAST_DISCONNECT_REASON.store(info.wifi_sta_disconnected.reason);
    WIFI_DISCONNECTED_PENDING.store(true);
    WIFI_RETRY_PENDING.store(true);
    break;

  case ARDUINO_EVENT_WIFI_STA_LOST_IP:
    WIFI_CONNECTED.store(false);
    break;

  default:
    break;
  }
}

void wifi_event_init()
{
  WiFi.onEvent(wifi_event_handler);
}

static void process_wifi_events()
{
  if (WIFI_DISCONNECTED_PENDING.exchange(false))
  {
    const uint8_t reason = WIFI_LAST_DISCONNECT_REASON.load();
    log_boot_message("WIFI", "Disconnected, reason=%u. Reconnect scheduled.", reason);
  }

  if (WIFI_GOT_IP_PENDING.exchange(false))
  {
    String ip = WiFi.localIP().toString();
    log_boot_message("WIFI", "Got IP: %s", ip.c_str());
  }
}

static void wifi_reconnect_task(void *pvParameters)
{
  static const uint32_t WIFI_RETRY_MIN_MS = 1000;
  static const uint32_t WIFI_RETRY_MAX_MS = 30000;
  uint32_t retry_delay = WIFI_RETRY_MIN_MS;

  while (true)
  {
    if (WIFI_CONNECTED.load())
    {
      retry_delay = WIFI_RETRY_MIN_MS;
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    // One reconnect attempt per DISCONNECTED event. A failed connection
    // attempt produces another DISCONNECTED event, which schedules the next
    // retry. This avoids calling esp_wifi_connect() while it is already busy.
    if (!WIFI_RETRY_PENDING.exchange(false))
    {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    vTaskDelay(pdMS_TO_TICKS(retry_delay));

    if (WIFI_CONNECTED.load())
    {
      retry_delay = WIFI_RETRY_MIN_MS;
      continue;
    }

    log_boot_message("WIFI", "Reconnect attempt; backoff=%lu ms", (unsigned long)retry_delay);

    if (!WiFi.reconnect())
    {
      // If the reconnect call itself could not be started, schedule another
      // attempt instead of spinning on esp_wifi_connect().
      WIFI_RETRY_PENDING.store(true);
      log_boot_message("WIFI", "WiFi.reconnect() could not start");
    }
    else
    {
      // Normally a connection attempt ends in GOT_IP or another DISCONNECTED
      // event. Guard against a driver attempt getting stuck forever.
      const uint32_t attempt_started = millis();
      while (!WIFI_CONNECTED.load() &&
             !WIFI_RETRY_PENDING.load() &&
             millis() - attempt_started < 15000)
      {
        vTaskDelay(pdMS_TO_TICKS(100));
      }

      if (!WIFI_CONNECTED.load() && !WIFI_RETRY_PENDING.load())
      {
        log_boot_message("WIFI", "Reconnect attempt timed out; resetting STA attempt");
        WiFi.disconnect(false, false);
        WIFI_RETRY_PENDING.store(true);
      }
    }

    retry_delay = (retry_delay < WIFI_RETRY_MAX_MS / 2)
                      ? retry_delay * 2
                      : WIFI_RETRY_MAX_MS;
  }
}

static bool system_time_valid()
{
#if ENABLE_NTP
  time_t now = time(nullptr);
  struct tm timeinfo{};
  localtime_r(&now, &timeinfo);
  return timeinfo.tm_year > (2016 - 1900);
#else
  return true;
#endif
}

void pause_tasks()
{
  log_boot_message("ESP", "Pausing tasks");
  for (int i = 0; i < MAX_TASKS; i++)
  {
    if (task_handles[i] != NULL)
    {
      vTaskSuspend(task_handles[i]);
    }
  }
}

void enter_powersave()
{
  log_boot_message("ESP", "Entering power save mode");

  PANEL_BRIGHTNESS = 0;
  // esp_wifi_set_ps(WIFI_PS_MAX_MODEM);

  POWER_SAVING = true;
  activate_power_save_fn = true;

  // esp_pm_config_esp32s3_t pm_config = {
  //     .max_freq_mhz = 80,
  //     .min_freq_mhz = 80,
  //     .light_sleep_enable = true};

  // esp_pm_configure(&pm_config);
}

void exit_powersave()
{
  log_boot_message("ESP", "Exiting power save mode");

  // esp_pm_config_esp32s3_t pm_config = {
  //     .max_freq_mhz = 240,
  //     .min_freq_mhz = 240,
  //     .light_sleep_enable = false};

  // esp_pm_configure(&pm_config);

  // esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  POWER_SAVING = false;
  activate_power_save_fn = true;

  // for (int i = 0; i < MAX_TASKS; i++)
  // {
  //   if (task_handles[i] != NULL)
  //   {
  //     vTaskResume(task_handles[i]);
  //   }
  // }
  PANEL_BRIGHTNESS = LAST_PANEL_BRIGHTNESS;
}

void mqtt_callback(char *topic, byte *payload, unsigned int length)
{
  log_boot_message("MQTT", "Received topic: %s", topic);
  String val((const char *)payload, length);
  if (strcmp(topic, mqtt_topic_brightness) == 0)
  {
    int brightness = val.toInt();
    PANEL_BRIGHTNESS = brightness;
  }
  else if (strcmp(topic, mqtt_topic_dht_2) == 0)
  {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, val);
    if (err)
    {
      log_boot_message("DHT2", "Invalid JSON");
      return;
    }

    xSemaphoreTake(dht_mutex, portMAX_DELAY);
    dht_2_temperature = doc["temperature"] | dht_2_temperature;
    dht_2_humidity = doc["humidity"] | dht_2_humidity;
    xSemaphoreGive(dht_mutex);
  }
  else if (strcmp(topic, mqtt_topic_power) == 0)
  {
    POWER_MODE = (val == "on");
    if (POWER_MODE && !SLEEP_CLOCK)
    {
      exit_powersave();
    }
    else
    {
      enter_powersave();
    }
    activate_power_save_fn = true;
  }
  else if (strcmp(topic, mqtt_topic_sleep_mode) == 0)
  {
    SLEEP_CLOCK = (val == "on");
    set_palette(SLEEP_CLOCK);
    if (SLEEP_CLOCK)
    {
      enter_powersave();
    }
    else if (POWER_MODE)
    {
      exit_powersave();
    }
    activate_power_save_fn = true;
  }
  else if (strcmp(topic, mqtt_topic_animonly) == 0)
  {
    ANIM_ONLY_MODE = (val == "on");
  }
  else if (strcmp(topic, mqtt_topic_calendar) == 0)
  {
    log_boot_message("CAL", "Got calendar");
    log_boot_message("CAL", "%s", val.c_str());
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, val);
    if (err)
    {
      log_boot_message("CAL", "Error parsing calendar JSON");
      return;
    }

    xSemaphoreTake(calendar_mutex, portMAX_DELAY);
    date_colors.clear();
    JsonObject colors = doc.as<JsonObject>();
    for (JsonPair p : colors)
    {
      String date = p.key().c_str();
      date_colors[date] = p.value().as<uint8_t>();
    }

    xSemaphoreGive(calendar_mutex);
    log_boot_message("CAL", "Updated");
  }
  else if (strcmp(topic, mqtt_topic_ledcolor) == 0)
  {
    // LED_ONLY_COLOR = dma_display->color565(r,g,b);
  }
  else if (strcmp(topic, mqtt_topic_ledmode) == 0)
  {
    LED_ONLY_MODE = (val == "on");
  }
  else if (strcmp(topic, mqtt_topic_disable_anims) == 0)
  {
    ANIM_DISABLE = (val == "on");
  }
  else if (strcmp(topic, mqtt_topic_animation) == 0)
  {
    log_boot_message("GIF", "Setting animation category to: %s", val.c_str());
    if (!PANEL_FRAMES.count(val))
    {
      log_boot_message("GIF", "Received invalid animation: %s", val.c_str());
      return;
    }
    set_current_frame_safe(val);
  }
}

static void build_mqtt_client_id(char *buffer, size_t buffer_size)
{
  const uint64_t chip_id = ESP.getEfuseMac();
  snprintf(buffer,
           buffer_size,
           "ESP32Client-%04X%08X",
           (unsigned int)((chip_id >> 32) & 0xFFFF),
           (unsigned int)(chip_id & 0xFFFFFFFF));
}

static bool mqtt_subscribe_all()
{
  const char *topics[] = {
      mqtt_topic_dht_2,
      mqtt_topic_power,
      mqtt_topic_animonly,
      mqtt_topic_calendar,
      mqtt_topic_disable_anims,
      mqtt_topic_sleep_mode,
      mqtt_topic_animation,
      mqtt_topic_ledmode,
      mqtt_topic_ledcolor,
      mqtt_topic_brightness};

  for (const char *topic : topics)
  {
    if (!mqttclient.subscribe(topic))
    {
      log_boot_message("MQTT", "Subscribe failed: %s", topic);
      return false;
    }
  }

  return true;
}

void mqtt_task(void *pvParameters)
{
  static const uint32_t MQTT_RETRY_MIN_MS = 1000;
  static const uint32_t MQTT_RETRY_MAX_MS = 30000;

  mqttclient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttclient.setCallback(mqtt_callback);
  mqttclient.setKeepAlive(30);
  mqttclient.setSocketTimeout(10);

  if (!mqttclient.setBufferSize(1024))
  {
    log_boot_message("MQTT", "Failed to allocate 1024-byte MQTT buffer");
  }

  // Arduino-ESP32 defaults the TLS handshake timeout to 120 seconds.
  // A shorter timeout prevents a dead broker/TLS negotiation from blocking
  // this task for two minutes.
  espClient.setHandshakeTimeout(15);

  char mqtt_client_id[40];
  build_mqtt_client_id(mqtt_client_id, sizeof(mqtt_client_id));

  uint32_t next_mqtt_attempt = 0;
  uint32_t retry_delay = MQTT_RETRY_MIN_MS;
  bool waiting_for_clock_logged = false;
  MqttCmd cmd{};

  while (1)
  {
    if (!WIFI_CONNECTED.load())
    {
      mqtt_ready.store(false);
      mqtt_connected_state.store(false);

      // Wi-Fi disconnects invalidate TCP sockets. Do not attempt MQTT until
      // ARDUINO_EVENT_WIFI_STA_GOT_IP is received again.
      if (mqttclient.connected())
      {
        espClient.stop();
      }

      next_mqtt_attempt = 0;
      retry_delay = MQTT_RETRY_MIN_MS;
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

#if ENABLE_NTP
    // X.509 validation needs a sane system clock. configTzTime() runs SNTP
    // asynchronously, so wait here instead of starting TLS with a 1970 clock.
    if (!system_time_valid())
    {
      mqtt_ready.store(false);
      mqtt_connected_state.store(false);
      if (!waiting_for_clock_logged)
      {
        log_boot_message("MQTT", "Waiting for NTP before TLS connection");
        waiting_for_clock_logged = true;
      }
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    waiting_for_clock_logged = false;
#endif

    if (!mqttclient.connected())
    {
      mqtt_ready.store(false);
      mqtt_connected_state.store(false);

      const uint32_t now = millis();
      if (next_mqtt_attempt == 0 || (int32_t)(now - next_mqtt_attempt) >= 0)
      {
        log_boot_message("MQTT", "Connecting as %s", mqtt_client_id);

        if (mqttclient.connect(mqtt_client_id, MQTT_USER, MQTT_PASS))
        {
          if (mqtt_subscribe_all())
          {
            retry_delay = MQTT_RETRY_MIN_MS;
            next_mqtt_attempt = 0;
            mqtt_ready.store(true);
            mqtt_connected_state.store(true);
            log_boot_message("MQTT", "Connected and subscribed");
          }
          else
          {
            mqttclient.disconnect();
            next_mqtt_attempt = millis() + retry_delay;
            retry_delay = (retry_delay < MQTT_RETRY_MAX_MS / 2) ? retry_delay * 2 : MQTT_RETRY_MAX_MS;
          }
        }
        else
        {
          const int mqtt_state = mqttclient.state();
          log_boot_message("MQTT", "Connect failed, state=%d; retry in %lu ms", mqtt_state, (unsigned long)retry_delay);

          if (mqtt_state == MQTT_CONNECT_FAILED)
          {
            char tls_error[128] = {0};
            const int tls_code = espClient.lastError(tls_error, sizeof(tls_error));
            log_boot_message("TLS", "Last error=%d: %s", tls_code, tls_error);
          }

          espClient.stop();
          next_mqtt_attempt = millis() + retry_delay;
          retry_delay = (retry_delay < MQTT_RETRY_MAX_MS / 2) ? retry_delay * 2 : MQTT_RETRY_MAX_MS;
        }
      }

      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    if (!mqttclient.loop())
    {
      mqtt_ready.store(false);
      mqtt_connected_state.store(false);
      log_boot_message("MQTT", "Connection lost, state=%d", mqttclient.state());
      espClient.stop();
      retry_delay = MQTT_RETRY_MIN_MS;
      next_mqtt_attempt = millis() + retry_delay;
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    mqtt_ready.store(true);
    mqtt_connected_state.store(true);

    // Limit each drain pass so incoming MQTT traffic and keepalive always get
    // CPU time even if another task floods the publish queue.
    int processed = 0;
    while (processed < 8 && mqttclient.connected() && xQueueReceive(mqtt_queue, &cmd, 0) == pdPASS)
    {
      if (cmd.type == MQTT_CMD_PUBLISH)
      {
        if (!mqttclient.publish(cmd.topic, cmd.payload, cmd.retained))
        {
          log_boot_message("MQTT", "Publish failed: %s", cmd.topic);
          break;
        }
      }

      mqttclient.loop();
      processed++;
    }

    vTaskDelay(pdMS_TO_TICKS(POWER_SAVING ? 100 : 30));
  }
}

void mqtt_publish(void *pvParameters)
{
  vTaskDelay(pdMS_TO_TICKS(2500));
  while (1)
  {
    if (dht_temperature > -99 && dht_humidity > -99)
    {
      char payload[128];

      xSemaphoreTake(dht_mutex, portMAX_DELAY);
      snprintf(payload,
               sizeof(payload),
               "{\"temperature\":%.2f,\"humidity\":%.2f}",
               dht_temperature,
               dht_humidity);
      xSemaphoreGive(dht_mutex);

      // if (!mqtt_enqueue_publish(mqtt_topic_dht, payload, false, pdMS_TO_TICKS(10)))
      // {
      //   log_boot_message("MQTT", "Publish queue full for dht");
      // }
    }

    if (POWER_SAVING)
    {
      vTaskDelay(pdMS_TO_TICKS(61000));
    }
    else
    {
      vTaskDelay(pdMS_TO_TICKS(16000));
    }
  }
}

void GIFDraw(GIFDRAW *pDraw)
{
  uint8_t *s;
  uint16_t *d, *usPalette, usTemp[320];
  int x, y;

  noInterrupts();
  usPalette = pDraw->pPalette;
  y = pDraw->iY + pDraw->y; // current line

  s = pDraw->pPixels;
  if (pDraw->ucDisposalMethod == 2) // restore to background color
  {
    for (x = 0; x < pDraw->iWidth; x++)
    {
      if (s[x] == pDraw->ucTransparent)
        s[x] = pDraw->ucBackground;
    }
    pDraw->ucHasTransparency = 0;
  }
  // Apply the new pixels to the main image
  if (pDraw->ucHasTransparency) // if transparency used
  {
    uint8_t *pEnd, c, ucTransparent = pDraw->ucTransparent;
    int x, iCount;
    pEnd = s + pDraw->iWidth;
    x = 0;
    iCount = 0; // count non-transparent pixels
    while (x < pDraw->iWidth)
    {
      c = ucTransparent - 1;
      d = usTemp;
      while (c != ucTransparent && s < pEnd)
      {
        c = *s++;
        if (c == ucTransparent) // done, stop
        {
          s--; // back up to treat it like transparent
        }
        else // opaque
        {
          *d++ = usPalette[c];
          iCount++;
        }
      } // while looking for opaque pixels
      if (iCount) // any opaque pixels?
      {
        for (int xOffset = 0; xOffset < iCount; xOffset++)
        {
          // dma_display->drawPixel(x + xOffset + pDraw->iX, y, usTemp[xOffset]);
          GIF_BUFFER[y * 64 + (x + xOffset + pDraw->iX)] = usTemp[xOffset];
        }
        x += iCount;
        iCount = 0;
      }
      // no, look for a run of transparent pixels
      c = ucTransparent;
      while (c == ucTransparent && s < pEnd)
      {
        c = *s++;
        if (c == ucTransparent)
          iCount++;
        else
          s--;
      }
      if (iCount)
      {
        x += iCount; // skip these
        iCount = 0;
      }
    }
  }
  else
  {
    s = pDraw->pPixels;
    // Translate the 8-bit pixels through the RGB565 palette (already byte reversed)
    for (x = 0; x < pDraw->iWidth; x++)
    {
      // dma_display->drawPixel(x + pDraw->iX, y, usPalette[*s++]);
      GIF_BUFFER[y * 64 + (x + pDraw->iX)] = usPalette[*s++];
    }
  }
  interrupts();
} /* GIFDraw() */

void gif_task(void *pvParameters)
{
  while (!GIF_BUFFER || !display_manager)
  {
    vTaskDelay(pdMS_TO_TICKS(2500));
  }
  while (1)
  {
    if (POWER_SAVING)
    {
      vTaskDelay(pdMS_TO_TICKS(6000));
      continue;
    }
    if (ANIM_DISABLE)
    {
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    gif_index++;

    String selectedFrame = get_current_frame_safe();
    auto &myframes = PANEL_FRAMES[selectedFrame];

    if (myframes.empty())
    {
      vTaskDelay(pdMS_TO_TICKS(2500));
      continue;
    }
    if (played_gif >= myframes.size())
    {
      played_gif = 0;
    }

    log_boot_message("GIF", "Playing gif: %s, ID: %d", selectedFrame.c_str(), played_gif);
    gif.open(myframes[played_gif].data, myframes[played_gif].size, GIFDraw);

    int frameDelay = 0;
    int then = 0;

    while (gif.playFrame(true, &frameDelay))
    {
      if (POWER_SAVING)
      {
        break;
      }
      gif_index++;
      display_manager->gif_module.set_last_hash(0);
      vTaskDelay(pdMS_TO_TICKS(frameDelay));

      then += frameDelay;
      if (then > maxGifDuration)
      {
        break;
      }
    }

    gif.close();
    played_gif++;
  }
}

#define MAX_BOOT_LINES 10
void boot_message(String message)
{
  log_boot_message("ESP", "BOOT: %s", message.c_str());

  static String lines[MAX_BOOT_LINES];
  static int index = 0;
  static int count = 0;

  lines[index] = message;
  index = (index + 1) % MAX_BOOT_LINES;
  if (count < MAX_BOOT_LINES)
    count++;
  int start = (count == MAX_BOOT_LINES) ? index : 0;

  if (!dma_display)
  {
    return;
  }

  dma_display->clearScreen();
  dma_display->setCursor(0, 5);

  for (int i = 0; i < count; i++)
  {
    int lineIndex = (start + i) % MAX_BOOT_LINES;
    dma_display->println(lines[lineIndex]);
  }
  dma_display->flipDMABuffer();
}

void configure_panel(bool double_buff)
{
  HUB75_I2S_CFG::i2s_pins _pins = {G1_PIN, B1_PIN, R1_PIN, G2_PIN, B2_PIN, R2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};
  HUB75_I2S_CFG mxconfig(
      PANEL_RES_X, // module width
      PANEL_RES_Y, // module height
      PANEL_CHAIN, // Chain length
      _pins);

  mxconfig.double_buff = double_buff;
  mxconfig.clkphase = false;
  mxconfig.latch_blanking = 2;
  mxconfig.min_refresh_rate = 90;
  // mxconfig.i2sspeed = HUB75_I2S_CFG::HZ_10M;

  // Display Setup
  dma_display = new MatrixPanel_I2S_DMA(mxconfig);
  set_palette(SLEEP_CLOCK);
  dma_display->begin();
  dma_display->clearScreen();
  dma_display->setBrightness8(DEFAULT_BRIGHTNESS); // 0-255
  PANEL_BRIGHTNESS = DEFAULT_BRIGHTNESS;

  dma_display->setTextSize(1);     // size 1 == 8 pixels high
  dma_display->setTextWrap(false); // Don't wrap at end of line - will do ourselves
  dma_display->setTextColor(dma_display->color444(15, 15, 15));
  dma_display->setFont(&TomThumb);
}

void setup()
{
  Serial.begin(115200);
  log_boot_message("ESP", "Starting!");
  log_boot_message("ESP", "Firmware compiled on %s at %s", __DATE__, __TIME__);

  boot_message("Firmware:");
  boot_message(String(" ") + __DATE__);
  boot_message(String(" ") + __TIME__);

  boot_message("WIFI!");
  WiFi.mode(WIFI_STA);
  // Use one deterministic reconnect owner instead of mixing Arduino's
  // auto-reconnect with manual reconnect attempts.
  WiFi.setAutoReconnect(false);
  wifi_event_init();

  if (!WiFi.config(local_IP, gateway, subnet, primaryDNS, secondaryDNS))
  {
    log_boot_message("ESP", "STA Failed to configure");
  }

  // WiFi.begin() starts the first connection attempt. Subsequent attempts
  // are owned exclusively by wifi_reconnect_task.
  WiFi.setHostname("IR-ESP");
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  xTaskCreate(wifi_reconnect_task, "wifi_reconnect", 4096, NULL, 3, &task_handles[5]);

  boot_message("LittleFS!");
  if (!LittleFS.begin(false))
  {
    log_boot_message("ESP", "An Error has occurred while mounting SPIFFS");
  }

  // Give the initial connection some time, but do not block the whole device
  // forever if the AP is unavailable. The reconnect task continues afterward.
  const uint32_t wifi_start = millis();
  uint32_t last_wifi_wait_log = 0;
  while (!WIFI_CONNECTED.load() && millis() - wifi_start < 15000)
  {
    process_wifi_events();
    const uint32_t now = millis();
    if (now - last_wifi_wait_log >= 1000)
    {
      last_wifi_wait_log = now;
      log_boot_message("ESP", "Waiting for WiFi IP...");
    }
    delay(100);
  }

  process_wifi_events();
  boot_message(WIFI_CONNECTED.load() ? "WIFI OK" : "WIFI RETRY");
  espClient.setCACert(CA_CERT);

  boot_message("PANEL!");
  configure_panel(false);
  LED_ONLY_COLOR = dma_display->color565(255, 0, 0);

#if ENABLE_GIFS
  boot_message("GIFS LOAD!");
  loadGifsByCategory();
  boot_message("GIFS: " + String(LOADED_ANIMATIONS));
  boot_message("BUFFER!");
  gif.begin(GIF_PALETTE_RGB565_LE);
  GIF_BUFFER = (uint16_t *)ps_malloc(64 * 64 * 2);
  if (!GIF_BUFFER)
  {
    log_boot_message("GIF", "ps_malloc failed for GIF BUFFER");
    return;
  }
  memset(GIF_BUFFER, 0, 64 * 64 * 2);
#endif

  boot_message("TASKS!");
  dht_mutex = xSemaphoreCreateMutex();
  calendar_mutex = xSemaphoreCreateMutex();
  frame_mutex = xSemaphoreCreateMutex();
  mqtt_queue = xQueueCreate(16, sizeof(MqttCmd));

  if (!dht_mutex || !calendar_mutex || !frame_mutex || !mqtt_queue)
  {
    log_boot_message("SYS", "Failed to create mutexes or mqtt queue");
    abort();
  }

  task_handles[0] = NULL;

#if ENABLE_GIFS
  xTaskCreate(gif_task, "gif_task", 4096, NULL, 0, &task_handles[3]);
#endif

#if ENABLE_NTP
  // Start SNTP before MQTT. TLS certificate validation depends on valid time.
  configTzTime(MY_TIMEZONE, NTP_SERVER, NTP_SERVER_FALLBACK);

  boot_message("WAIT CLOCK!");
  const uint32_t ntp_start = millis();
  while (WIFI_CONNECTED.load() && !system_time_valid() && millis() - ntp_start < 10000)
  {
    process_wifi_events();
    delay(100);
  }
  boot_message(system_time_valid() ? "CLOCK OK" : "CLOCK ASYNC");
#endif

#if ENABLE_MQTT
  // PubSubClient is owned by a single task. Other tasks publish through
  // mqtt_queue, avoiding concurrent access to the client object.
  xTaskCreate(mqtt_task, "mqtt_task", 8192, NULL, 2, &task_handles[1]);
  // xTaskCreate(mqtt_publish, "mqtt_publish", 8192, NULL, 0, &task_handles[2]);
  xTaskCreate(log_task, "log_task", 5012, NULL, 0, &task_handles[4]);
#endif

#if ENABLE_OTA
  boot_message("OTA!");
  ArduinoOTA.setPasswordHash(OTA_UPDATE_PASS);
  ArduinoOTA.onStart([]()
                     {
                       OTA_UPDATING = 1;
                       dma_display->clearScreen();
                       dma_display->stopDMAoutput();
                       String type = (ArduinoOTA.getCommand() == U_FLASH) ? "sketch" : "filesystem";
                       log_boot_message("OTA", "Start updating %s", type.c_str());
                       pause_tasks();
                       // TaskHandle_t loopHandle = xTaskGetHandle("loopTask");

                       // if (loopHandle != NULL) {
                       //   vTaskSuspend(loopHandle);
                       // }
                     });
  ArduinoOTA.onEnd([]()
                   { log_boot_message("OTA", "End"); });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total)
                        { log_boot_message("OTA", "Progress: %u%%", (progress / (total / 100))); });
  ArduinoOTA.onError([](ota_error_t error)
                     { log_boot_message("OTA", "Error[%u]: ", error); esp_restart(); });
  ArduinoOTA.begin();
  boot_message("OTA OK");
#endif

#if ENABLE_MQTT
  boot_message("WAIT MQTT!");
  const uint32_t mqtt_start = millis();
  while (!mqtt_ready.load() && millis() - mqtt_start < 20000)
  {
    process_wifi_events();
    delay(100);
  }

  if (mqtt_ready.load())
  {
    log_boot_message("ESP", "MQTT connected.");
    boot_message("MQTT OK");
  }
  else
  {
    log_boot_message("ESP", "MQTT not ready yet; reconnect task continues in background.");
    boot_message("MQTT RETRY");
  }
#endif
}

void draw_guide()
{
  // uint16_t rgb_color = rainbow565(t % 256);
  // int x = t % (dma_display->width() + 10);
  // int x2 = (t + 16) % (dma_display->width() + 10);

  // CENTER LINE
  // dma_display->fillRect(31, 0, 2, 64, myWHITE);

  // dma_display->drawRect(1, 1, 62, 62, rgb_color_rect);
  // dma_display->fillCircle(x - 5, 55, 5, rgb_color);
  // dma_display->fillCircle(x2 - 5, 55, 5, rgb_color);
}

// ---- LOOP ----
void loop()
{
  static const uint32_t frameDelayMs = 1000 / 100;
  static uint32_t lastFrameTime = 0;

#if ENABLE_OTA
  ArduinoOTA.handle();
  if (OTA_UPDATING)
  {
    return;
  }
#endif

  process_wifi_events();

  // Wi-Fi reconnection is handled by wifi_reconnect_task. The main loop
  // keeps running while the network is temporarily unavailable.

  if (!POWER_MODE && activate_power_save_fn)
  {
    display_manager->force_redraw();
    dma_display->clearScreen();
    dma_display->setBrightness8(0);
    LAST_PANEL_BRIGHTNESS = 0;
    activate_power_save_fn = false;
  }
  if (!POWER_MODE)
  {
    delay(10000);
    return;
  }

  if (SLEEP_CLOCK && activate_power_save_fn)
  {
    dma_display->setBrightness8(5);
    LAST_PANEL_BRIGHTNESS = 0;
    dma_display->clearScreen();
    activate_power_save_fn = false;
  }

  if (PANEL_BRIGHTNESS != LAST_PANEL_BRIGHTNESS && POWER_MODE && !POWER_SAVING && !SLEEP_CLOCK)
  {
    dma_display->setBrightness8(PANEL_BRIGHTNESS);
    LAST_PANEL_BRIGHTNESS = PANEL_BRIGHTNESS;
  }

  if (LED_ONLY_MODE)
  {
    dma_display->fillRect(0, 0, PANEL_RES_X * PANEL_CHAIN, PANEL_RES_Y * PANEL_CHAIN, LED_ONLY_COLOR);
    dma_display->flipDMABuffer();
    delay(500);
    return;
  }

  int damaged = display_manager->draw_all();
  if (damaged)
  {
    delay(8);
  }
}