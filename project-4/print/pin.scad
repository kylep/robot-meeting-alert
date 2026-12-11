// Snap-in pivot pin for the pan-tilt's rear pivot, instead of an M3 bolt.
//
// Pushed in from behind: through the bracket's rear arm (a 2.8 mm hole, 4 mm thick), across the
// gap, into the slot in the yoke's post. A small bump just past the arm squeezes through the
// hole and then stops the pin backing out. The plain end turns in the post's slot.
//
// Prints lying on its side, on a flat cut along its length, so the layers run along the pin
// and it can't snap across them. The head is cut by the same flat.
//
// part = "set": four pins, shaft 2.2 / 2.4 / 2.6 / 2.8 mm, marked with 1 to 4 notches in the
// head, because the printed hole's real size isn't known. part = "pin": one, of shaft_d.

part = "set";
shaft_d = 2.4;      // the size that fitted best in the printed 2.8 mm hole

len = 15;            // under the head: arm 4 + gap 6 + post 4, and 1 over, so the full width
                     // still sits in the post if the bracket is 2 mm further back. The servo is 6 mm beyond.
arm_t = 4;           // the bracket's rear arm
head_d = 8;
head_t = 1.6;
bump = 0.25;         // how far the bump stands out all round
bump_gap = 0.3;      // free play between the arm's inner face and the bump
bump_ramp = 1.8;     // long slope on the tip side, so it pushes in easily
flat = 0.3;          // depth of the flat it prints on

$fn = 64;
eps = 0.01;

module pin(d, notches = 0) {
  r = d / 2;
  b0 = arm_t + bump_gap;   // the bump's steep face, which holds it in
  intersection() {
    difference() {
      rotate([0, 90, 0]) rotate_extrude() polygon([
        [0, -head_t], [head_d / 2, -head_t], [head_d / 2, 0], [r, 0],
        [r, b0], [r + bump, b0 + 0.1], [r + bump, b0 + 0.6], [r, b0 + 0.6 + bump_ramp],
        [r, len - 0.8], [r - 0.5, len], [0, len]]);
      for (i = [0 : 1 : notches - 1]) translate([-head_t - eps, (i - (notches - 1) / 2) * 1.6, head_d / 2])
        rotate([0, 90, 0]) cylinder(d = 1, h = head_t + 2 * eps);
    }
    translate([-head_t - 1, -head_d, -(r - flat)]) cube([len + head_t + 2, 2 * head_d, head_d]);
  }
}

module on_bed(d, notches) { translate([0, 0, d / 2 - flat]) pin(d, notches); }

if (part == "set") {
  for (i = [0 : 3]) translate([0, i * 11, 0]) on_bed(2.2 + 0.2 * i, i + 1);
} else {
  on_bed(shaft_d, 0);
}
