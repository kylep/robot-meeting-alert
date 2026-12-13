include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0, 0, pc_y]) rotate([-90, 0, 0]) plate_clip();
