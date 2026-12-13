// Fit test: real geometry cut from the parts, packed with 6 mm gaps (generated).
M = "stl/speaker-block/coupon/";
module p(n) { import(str(M, n, ".stl")); }
translate([-52.90, -3.60, -0.00]) p("J_pclip");
translate([39.35, 61.50, -0.00]) p("H_frontpanel");
translate([41.40, -36.00, -0.00]) p("G_recess");
translate([66.50, -34.00, 0.00]) p("I_cclip");
translate([87.20, 62.00, -0.00]) p("D_crowncorner");
translate([107.20, 62.00, -0.00]) p("E_bafflecorner");
translate([32.00, 105.90, -0.00]) p("F_dock");
translate([12.60, 76.90, -0.00]) p("B_rail");
translate([21.10, 39.90, -0.00]) p("A_window");
translate([72.10, 132.85, -0.00]) p("C_panelrail");
translate([115.60, 69.40, -0.00]) p("M_rings");
translate([159.60, 68.40, -0.00]) p("L_backer");
translate([174.40, 68.20, -0.00]) p("K_cap");
