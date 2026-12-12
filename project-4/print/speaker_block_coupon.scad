// Fit test cut from the real parts (no simplified stand-ins). Prints in ~30-40 min, ~15 g.
// A: tray +x wall, y 24..46, z 28..61.7: crown-clip window + the wall the clip leans on
// B: tray +x wall, y -13..13, z 34..61.7: plate-clip rail with its ears
// C: tray front-left corner of the panel window: rail + groove, z 3..22 (slide the front panel in)
// D: crown +x corner, y 24..62: crown window, locating pin column; deck down
// E: baffle +x, y 24..62: clip notch, keeper, pin hole; flange down
// plus: one crown clip, one plate clip, the cap, a 20 mm piece of front panel with the LED + button bores
include <speaker_block.scad>
part = "none";   // only the coupon, not the whole assembly
module boxcut(a, b) { intersection() { children(); translate(a) cube(b - a); } }
translate([0, 0, 0]) translate([-40, 0, -28]) boxcut([53, 24, 28], [64, 46, split]) tray();
translate([-25, 0, -34]) boxcut([53, -13, 34], [64, 13, split]) tray();
translate([-10, 80, -3]) boxcut([18, -69, 3], [32, -57, 22]) tray();
translate([10, 0, deck_top]) rotate([180, 0, 0]) boxcut([48, 24, crown_z - 3], [64, 62, deck_top]) crown();
translate([30, 0, split + bfl_t]) rotate([180, 0, 0]) boxcut([49, 24, 30], [64, 62, split + bfl_t]) baffle();
translate([-60, -20, 0]) translate([0, 0, cc_hw]) rotate([-90, 0, 0]) translate([0, -35, 0]) crown_clip(35);
translate([-75, -20, 0]) translate([0, 0, pc_y]) rotate([-90, 0, 0]) plate_clip();
translate([-80, 60, 0]) cap();
translate([-60, 80, 0]) rotate([90, 0, 0]) translate([0, p_out, 0]) boxcut([6, -p_out - 1, 10], [26, -50, 52]) front_panel();
