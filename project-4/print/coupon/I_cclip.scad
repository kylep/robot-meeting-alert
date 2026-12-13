include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0, 0, cc_hw]) rotate([-90, 0, 0]) translate([0, -35, 0]) crown_clip(35);
