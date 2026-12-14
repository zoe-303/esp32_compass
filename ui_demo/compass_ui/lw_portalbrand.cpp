// Your setup page's look: the page a phone is shown on the board's own network.
//
// The designer's choices (WiFi by phone > Own look) are the starting point;
// what is set here wins over them. LCD Wizard writes this file afresh with
// every export: keep your copy. Without this file the board builds the same.
//
// portal_brand_configure() runs once, the first time a phone asks for the
// page. The fields:
//
//   b->title        the page's heading and title (Pickle Compass Setup)
//   b->bg, b->ink, b->accent
//                   colours as "#rrggbb" (or "#rgb"); "" leaves the page's own
//   b->css_file     a file on the flash filesystem (the export's data folder),
//                   linked after the page's own styles as /brand.css; "" none
//   b->logo, b->logo_len, b->logo_type
//                   the logo's bytes, as a file ("image/png" ...), sent as /logo;
//                   NULL for none
//   b->logo_height  in pixels
//
// The page must work on a phone's sign-in sheet with no internet: everything
// it uses has to come from the board - no fonts or pictures from elsewhere.

#include "lw_wifi.h"
#include <stdio.h>

// static const uint8_t MY_LOGO[] = { 0x89, 0x50, 0x4e, 0x47 /* ... a PNG's bytes ... */ };

void portal_brand_configure(portal_brand_t * b)
{
    (void)b;
    // snprintf(b->title, sizeof(b->title), "Soil station 3");
    // snprintf(b->bg, sizeof(b->bg), "#101418");
    // snprintf(b->ink, sizeof(b->ink), "#F0F0F0");
    // snprintf(b->accent, sizeof(b->accent), "#FF8800");
    // snprintf(b->css_file, sizeof(b->css_file), "mine.css");
    // b->logo = MY_LOGO; b->logo_len = sizeof(MY_LOGO); b->logo_type = "image/png";
    // b->logo_height = 48;
}
