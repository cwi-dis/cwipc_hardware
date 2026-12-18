#include "iotsa.h"
#include "rssync_tool.h"
#include "display.h"

// CHANGE: Add application includes and declarations here


IotsaApplication application("RealSense Sync Converter");
DisplayMod displayMod(application);
IotsaRSSyncToolMod rssynctoolMod(application, displayMod);

// Standard setup() method, hands off most work to the application framework
void setup(void){
  application.setup();
  application.lateSetup();
}
 
// Standard loop() routine, hands off most work to the application framework
void loop(void){
  application.loop();
}

