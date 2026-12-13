include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0, 0, deck_top]) rotate([180, 0, 0]) boxcut([48, 24, crown_z - 3], [64, 62, deck_top]) crown();
