include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0,0,-34]) boxcut([53, -13, 34], [64, 13, split]) tray();
