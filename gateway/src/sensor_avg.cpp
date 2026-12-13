#include "sensor_avg.h"
#include "global.h"

static float bt[AVG_N], bh[AVG_N], bl[AVG_N], bd[AVG_N];
static int buf_idx = 0, buf_count = 0;

// light/dist use -1 for "no reading": those samples are skipped, never averaged in as 0.
static float avgValid(const float *b, bool skipNegative)
{
  float sum = 0; int n = 0;
  for (int i = 0; i < buf_count; i++) {
    if (skipNegative && b[i] < 0) continue;
    sum += b[i]; n++;
  }
  return n ? sum / n : -1;
}

// caller must hold xSensorMutex
static bool computeLocked(float *t, float *h, float *l, float *d)
{
  if (buf_count == 0) return false;          // nothing yet: never divide by zero
  *t = avgValid(bt, false);
  *h = avgValid(bh, false);
  *l = avgValid(bl, true);
  *d = avgValid(bd, true);
  return true;
}

void addSample(const SensorPacket &p)
{
  xSemaphoreTake(xSensorMutex, portMAX_DELAY);
  bt[buf_idx] = p.temp; bh[buf_idx] = p.hum; bl[buf_idx] = p.light; bd[buf_idx] = p.dist;
  buf_idx = (buf_idx + 1) % AVG_N;           // wrap-around
  if (buf_count < AVG_N) buf_count++;
  float t, h, l, d;
  if (computeLocked(&t, &h, &l, &d)) {       // keep the LAB globals = current averages
    glob_temperature = t; glob_humidity = h; glob_light = l; glob_dist = d;
  }
  xSemaphoreGive(xSensorMutex);
}

// After the node was offline the old window is stale: start a fresh one so averages/AI/CoreIOT never
// mix pre-outage and post-outage readings.
void clearSamples()
{
  xSemaphoreTake(xSensorMutex, portMAX_DELAY);
  buf_idx = 0; buf_count = 0;
  glob_light = -1; glob_dist = -1;
  xSemaphoreGive(xSensorMutex);
}

bool getAverage4(float *t, float *h, float *l, float *d)
{
  xSemaphoreTake(xSensorMutex, portMAX_DELAY);
  bool ok = computeLocked(t, h, l, d);
  xSemaphoreGive(xSensorMutex);
  return ok;
}

bool getAverage(float *t_avg, float *h_avg)
{
  float l, d;
  return getAverage4(t_avg, h_avg, &l, &d);
}
