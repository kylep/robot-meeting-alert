include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0, 0, deck_top]) rotate([180, 0, 0]) boxcut([-21, 28, 70], [23, 41, deck_top]) crown();
