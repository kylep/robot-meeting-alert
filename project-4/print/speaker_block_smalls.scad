// The small speaker-block parts packed on one plate (generated; 6 mm gaps).
M = "stl/speaker-block/";
module p(n) { import(str(M, n, ".stl")); }
translate([26.05, 61.50, -0.00]) p("front_print");
translate([84.15, -5.00, -0.00]) p("back_print");
translate([63.30, -3.60, -0.00]) p("plate_clip_print");
translate([76.60, -3.60, -0.00]) p("plate_clip_print");
translate([83.90, -34.00, 0.00]) p("crown_clip_print");
translate([93.70, -34.00, 0.00]) p("crown_clip_print");
translate([103.50, -34.00, 0.00]) p("crown_clip_print");
translate([113.30, -34.00, 0.00]) p("crown_clip_print");
translate([186.30, 4.30, -0.00]) p("cap");
translate([4.50, 68.40, -0.00]) p("btn_backer");
translate([15.00, 81.90, -0.00]) p("amp_shelf_print");
translate([51.60, 17.40, -0.00]) p("plug_dock_print");
translate([117.27, 67.30, -0.00]) p("hdr_cap_print");
translate([151.58, 72.70, -0.00]) p("knob_print");
