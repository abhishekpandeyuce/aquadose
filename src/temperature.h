#pragma once
#include <Arduino.h>

#define ONEWIRE_PIN 32

void  tempSetup();
// Call every loop(). Drives the non-blocking state machine.
void  tempUpdate(const char* nowTimestamp);

float tempGetCurrent();   // NAN if no valid reading yet
float tempGetMin();
float tempGetMax();
bool  tempIsAlertActive();
String tempGetLastReadTimestamp();
