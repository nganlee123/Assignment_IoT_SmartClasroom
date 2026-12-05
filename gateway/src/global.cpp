#include "global.h"
#include "secrets_include.h"

float glob_temperature = 0;
float glob_humidity    = 0;
float glob_light       = -1;
float glob_dist        = -1;

String ssid     = AP_SSID;          // from secrets.h (must be unique in the lab)
String password = AP_PASS;          // >= 8 characters or softAP() fails
String wifi_ssid     = "";
String wifi_password = "";

volatile bool isWifiConnected = false;
SemaphoreHandle_t xBinarySemaphoreInternet = NULL;   // created in setup() BEFORE any task starts
SemaphoreHandle_t xSensorMutex = NULL;
QueueHandle_t     qRx          = NULL;

volatile uint32_t g_lastRxMs = 0;
volatile uint32_t g_rxCount = 0, g_lostCount = 0;
volatile int8_t   g_linkRssi = 0;
volatile uint8_t  g_nodeFlags = 0;
volatile uint16_t g_nodeFw = 0;
volatile bool     g_nodeOtaBusy = false;

static String s_room = "unknown", s_env = "unknown", s_ai = "n/a";
static bool   s_cloud = false;

bool nodeOnline()
{
  uint32_t t = g_lastRxMs;
  return t != 0 && (uint32_t)(millis() - t) < NODE_TIMEOUT_MS;
}

// NOTE: never call these while already holding xSensorMutex (it is not recursive).
SnapshotShared getSharedSnapshot()
{
  SnapshotShared s;
  xSemaphoreTake(xSensorMutex, portMAX_DELAY);
  s.light = glob_light; s.dist = glob_dist;
  s.room = s_room; s.env = s_env; s.ai = s_ai; s.cloud = s_cloud;
  xSemaphoreGive(xSensorMutex);
  s.nodeOnline = nodeOnline();
  s.nodeFlags = g_nodeFlags;
  return s;
}
void setRoom(const char *v)  { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_room = v;  xSemaphoreGive(xSensorMutex); }
void setEnv(const char *v)   { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_env = v;   xSemaphoreGive(xSensorMutex); }
void setAi(const char *v)    { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_ai = v;    xSemaphoreGive(xSensorMutex); }
void setCloud(bool on)       { xSemaphoreTake(xSensorMutex, portMAX_DELAY); s_cloud = on; xSemaphoreGive(xSensorMutex); }
