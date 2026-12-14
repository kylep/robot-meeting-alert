include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
rotate([90, 0, 0]) translate([0, p_out, 0]) boxcut([9, -p_out - 1, 35], [23, -p_out + 12, 49]) front_panel();
