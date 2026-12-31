/*
 * Probe: EndRequest() while the user holds a gadget of the window that Intuition made
 * rdd: original look (prints whether a system gadget that is drawn again is as it was: also at the
 * window's edge, which lies above it)
 * rdd: the look is in ^  (?:then|after): .*borders (?P<look>as before|differ)
 */
#include "reqendheld.h"

int main(void) { return run(0, 5); }
