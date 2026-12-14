// Fit test 2 (2026-12-13), after the white coupon: the three changed fits only.
//   C_panelrail  panel groove now 0.12 play each side (was 0.25, ~0.3 loose)
//   I_cclip      crown clip with Kyle's flat catch, 2.4 deep (test in the white crown corner piece)
//   N_led        cut of the front panel round the LED tube: 4.4 lip at the face, 5.3 bore
M = "stl/speaker-block/coupon/";
module p(n) { import(str(M, n, ".stl")); }
translate([-18, 68.95, 0]) p("C_panelrail");
translate([-38.9, -34, 0]) p("I_cclip");
translate([21, 49, 0]) p("N_led");
