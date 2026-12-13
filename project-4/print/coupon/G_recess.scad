include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
boxcut([30, 36, 0], [78.5, 84, 8]) tray();
