include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0,0,-28]) boxcut([53, 24, 28], [64, 46, split]) tray();
