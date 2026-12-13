include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0, 0, split + bfl_t]) rotate([180, 0, 0]) boxcut([49, 24, 30], [64, 62, split + bfl_t]) baffle();
