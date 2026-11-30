#include "global.h"

float glob_temperature = 0;
float glob_humidity    = 0;
float glob_light       = -1;
float glob_dist        = -1;

String ssid     = "ESP32-TEAM01";   // TODO: your team number, must be unique in the lab
String password = "12345678";       // >= 8 characters or softAP() fails
String wifi_ssid     = "";
String wifi_password = "";

bool isWifiConnected = false;
SemaphoreHandle_t xBinarySemaphoreInternet = NULL;   // created in setup() BEFORE any task starts
SemaphoreHandle_t xSensorMutex = NULL;
QueueHandle_t     qSensor      = NULL;

static String s_room = "empty", s_env = "good", s_ai = "n/a";
static bool   s_cloud = false;

// NOTE: never call these while already holding xSensorMutex (it is not recursive).
SnapshotShared getSharedSnapshot()
{
  SnapshotShared s;
  xSemaphoreTake(xSensorMutex, portMAX_DELAY);
  s.light = glob_light; s.dist = glob_dist;
  s.room = s_room; s.env = s_env; s.ai = s_ai; s.cloud = s_cloud;
  xSemaphoreGive(xSensorMutex);
  return s;
}
void setRoom(const char *v)  { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_room = v;  xSemaphoreGive(xSensorMutex); }
void setEnv(const char *v)   { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_env = v;   xSemaphoreGive(xSensorMutex); }
void setAi(const char *v)    { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_ai = v;    xSemaphoreGive(xSensorMutex); }
void setCloud(bool on)       { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_cloud = on; xSemaphoreGive(xSensorMutex); }
