// Fit test 2 (2026-12-13), after the white coupon: the three changed fits only.
//   C_panelrail  panel groove now 0.12 play each side (was 0.25, ~0.3 loose)
//   I_cclip      crown clip with Kyle's flat catch, 2.4 deep (test in the white crown corner piece)
//   N_led        cut of the front panel round the LED tube (follows the current design; Kyle tested
//                the 4.4 lip version on 2026-12-13: ~3 mm too deep)
//   O_header     header holder: 35 mm slot (pin 1's factory end against the left wall), 0.4 floor
M = "stl/speaker-block/coupon/";
module p(n) { import(str(M, n, ".stl")); }
translate([-18, 68.95, 0]) p("C_panelrail");
translate([-38.9, -34, 0]) p("I_cclip");
translate([21, 49, 0]) p("N_led");
translate([51, 61, 0]) p("O_header");
