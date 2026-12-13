include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
btn_backer();
