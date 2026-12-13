include <../speaker_block.scad>
part = "none";
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
for (i = [0 : 2]) translate([i * 14, 0, 0]) difference() { cylinder(d = 11, h = 6); translate([0, 0, 1]) cylinder(d = [5.8, 6.0, 6.2][i], h = 6); for (k = [0 : i]) translate([4.6, -1 + k * 1.2, 5.5]) cube([1, 0.6, 1]); }
