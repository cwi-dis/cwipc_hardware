#include "iotsa.h"
#include "gray_counter.h"

// CHANGE: Add application includes and declarations here


IotsaApplication application("Greycode Video Synchronization");
IotsaGraycounterMod graycounterMod(application);

// Standard setup() method, hands off most work to the application framework
void setup(void){
  application.setup();
  application.lateSetup();
}
 
// Standard loop() routine, hands off most work to the application framework
void loop(void){
  application.loop();
}

