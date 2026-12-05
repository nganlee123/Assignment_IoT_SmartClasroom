#ifndef __TINY_ML__
#define __TINY_ML__

// Only the task entry point is public. The TensorFlow Lite headers are included inside tinyml.cpp and only
// when ai/train.py has generated classroom_model.h + model_meta.h, so the firmware also builds (and the
// rest of the system works) before a model exists.
#include <Arduino.h>
#include "global.h"

void tiny_ml_task(void *pvParameters);

#endif
