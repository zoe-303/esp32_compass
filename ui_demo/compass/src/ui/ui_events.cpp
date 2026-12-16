// Your callback implementations.
// This file is written fresh with every export, like every other file in it:
// keep your own copy and copy it back, or put your functions in a file of your
// own, which no export contains, and tick "Do not export to code".
// A file of your own: make it a .cpp, and start it with #include <Arduino.h> and
// #include "src/ui/ui.h" - the first for Serial and the rest of Arduino, the
// second so your functions keep the C names the screens call them by.

#include <Arduino.h>   // Serial, String, millis() and the rest
#include "ui.h"

void __attribute__((weak)) my_callback(lv_event_t * e)   // weak: one of your own anywhere in the sketch is used instead
{
    // TODO: your code here
}

