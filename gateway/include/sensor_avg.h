#pragma once
#include "shared_types.h"

#define AVG_N 10   // LAB4 Ex.1: 10 samples x 2 s = 20 s window

void addSample(const SensorPacket &p);                        // writer: espnow_rx_task
void clearSamples();                                          // node went away / came back: drop old data
bool getAverage(float *t_avg, float *h_avg);                  // reader: web server (LAB4 signature)
bool getAverage4(float *t, float *h, float *l, float *d);     // reader: AI, CoreIOT, rules
