// Speaker mount plate: the first print of the final desk robot (see docs/build-plan.md).
// Speaker: Adafruit 1314 (datasheet YF3-170201): 78 mm frame, 25 mm deep overall, magnet
// 32 mm across, 50 g, four 5 x 4 mm slotted holes on a 60 mm square. It sits cone-up on four
// 30 mm posts (5 mm under the magnet). Each post ends in a peg that goes through a speaker
// slot; a dab of hot glue on each peg holds it (peels off for repairs). fix = "screw" swaps
// the pegs for pilot holes if you find small screws. The plate later drops into a recess in
// the speaker block's floor; two floor hooks pass up through the edge slots and catch in the
// recesses. Prints flat, top up, no supports.
//
// part = "plate" (default) | "assembly" (plate + a speaker stand-in, for pictures)

part = "plate";
fix = "peg";       // "peg" (hot glue) or "screw" (pilot holes)

plate = 110;        // square plate side
plate_t = 4;
corner_r = 8;
hole_sp = 60;       // speaker tab spacing (Kyle's measurement; Adafruit spec agrees)
post_od = 9;
post_bore = 2.2;    // fix = "screw": pilot for a small self-tapping screw (~2.5-3 mm)
bore_depth = 10;
post_h = 30;        // above the plate: the speaker is 25 mm deep overall, so 5 mm to spare
peg_d = 3.4;        // fits the 5 x 4 mm slots with play either way
peg_h = 3;          // the tab is ~1 mm thick: 2 mm sticks up for the glue to grab
spk_slot = [5, 4];
gusset = 3;         // fillet cone at each post's foot

clip_w = 16;        // recesses for the speaker block's floor hooks, on two opposite edges
clip_d = 1.5;       // how far the recess is cut down
slot_l = 13; slot_w = 2.5;  // a slot through the plate inside each recess for the hook's tip
clip_in = 4;        // recess width, from 3 mm inside the edge
clip_off = 3;

foot_d = 12;        // pockets for rubber/felt feet under the plate
foot_t = 1;
foot_in = 10;

wire_w = 8;         // notch for the speaker leads
wire_d = 6;

spk = 78; spk_depth = 25; tab_t = 1;

$fn = 48;
eps = 0.01;

module rounded_square(s, r) {
  offset(r) square(s - 2 * r, center = true);
}

module plate() {
  difference() {
    union() {
      linear_extrude(plate_t) rounded_square(plate, corner_r);
      for (x = [-1, 1], y = [-1, 1]) translate([x * hole_sp / 2, y * hole_sp / 2, 0]) {
        cylinder(d = post_od, h = plate_t + post_h);
        if (fix == "peg") translate([0, 0, plate_t + post_h - eps]) {
          cylinder(d = peg_d, h = peg_h - 0.6 + eps);
          translate([0, 0, peg_h - 0.6]) cylinder(d1 = peg_d, d2 = peg_d - 1, h = 0.6);  // eased tip
        }
        translate([0, 0, plate_t - eps]) cylinder(d1 = post_od + 2 * gusset, d2 = post_od, h = gusset);
      }
    }
    if (fix == "screw") for (x = [-1, 1], y = [-1, 1])
      translate([x * hole_sp / 2, y * hole_sp / 2, plate_t + post_h - bore_depth]) cylinder(d = post_bore, h = bore_depth + eps);
    // clip recesses: a pocket in the top face near two opposite edges, with a slot through
    // it; the speaker block's floor hooks pass up through the slot and catch on the recess
    for (s = [-1, 1]) {
      cx = s * (plate / 2 - clip_off - clip_in / 2);
      translate([cx - clip_in / 2, -clip_w / 2, plate_t - clip_d]) cube([clip_in, clip_w, clip_d + eps]);
      translate([cx - slot_w / 2, -slot_l / 2, -eps]) cube([slot_w, slot_l, plate_t + 2 * eps]);
    }
    // felt pad pockets underneath
    for (x = [-1, 1], y = [-1, 1])
      translate([x * (plate / 2 - foot_in), y * (plate / 2 - foot_in), -eps]) cylinder(d = foot_d, h = foot_t + eps);
    // speaker lead notch at the back edge
    translate([-wire_w / 2, plate / 2 - wire_d, -eps]) cube([wire_w, wire_d + eps, plate_t + 2 * eps]);
  }
}

module speaker_standin() {  // for pictures only: frame, tabs and the magnet hanging below
  z = plate_t + post_h;
  color("DimGray") translate([0, 0, z]) difference() {
    linear_extrude(tab_t) rounded_square(spk, 4);
    for (x = [-1, 1], y = [-1, 1]) translate([x * hole_sp / 2, y * hole_sp / 2, -eps]) cube([spk_slot[0], spk_slot[1], 3], center = true);
    cylinder(d = 70, h = 3);
  }
  color("Silver") translate([0, 0, z - (spk_depth - tab_t)]) {
    cylinder(d = 32, h = 8);                                                       // magnet
    translate([0, 0, 8]) cylinder(d1 = 34, d2 = 74, h = spk_depth - tab_t - 8);    // basket
  }
}

if (part == "assembly") { color("WhiteSmoke") plate(); speaker_standin(); }
else if (part == "plate") plate();
