#pragma once
#include <WebServer.h>

extern WebServer server;

void webServerSetup();
// Called from main loop
void webServerHandle();
