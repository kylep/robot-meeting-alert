include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0,0,-3]) boxcut([18, -69, 3], [32, -57, 22]) tray();
