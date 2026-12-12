// The small speaker-block parts packed on one plate (generated; 6 mm gaps).
M = "stl/speaker-block/";
module p(n) { import(str(M, n, ".stl")); }
translate([26.15, 61.50, 0]) p("front_print");
translate([84.45, -5.00, 0]) p("back_print");
translate([63.70, -3.70, 0]) p("plate_clip_print");
translate([77.00, -3.70, 0]) p("plate_clip_print");
translate([84.30, -34.00, 0]) p("crown_clip_print");
translate([94.10, -34.00, 0]) p("crown_clip_print");
translate([103.90, -34.00, 0]) p("crown_clip_print");
translate([113.70, -34.00, 0]) p("crown_clip_print");
translate([186.70, 4.30, 0]) p("cap");
translate([4.50, 68.30, 0]) p("btn_backer");
translate([15.00, 81.80, 0]) p("amp_shelf_print");
translate([54.20, 65.00, 0]) p("plug_shroud");
