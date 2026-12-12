// Speaker mount plate: the first print of the final desk robot (see docs/build-plan.md).
// Speaker: Adafruit 1314 (datasheet YF3-170201, tolerance +-0.5 mm): 78 mm frame, 25 mm deep
// overall, magnet 32 mm across, 50 g, four 5 x 4 mm slotted holes on an 84 mm circle (a
// 59.4 mm square; Kyle measured ~60).
// It sits cone-up on four 30 mm posts (5 mm under the magnet). Each post ends in a peg that
// goes through a speaker slot; a blob of hot glue over each peg, wider than the slot, holds it,
// and a groove in the peg keys the glue in (peels off for repairs). fix = "screw" swaps the
// pegs for pilot holes if small screws turn up. The leads leave sideways between the posts.
//
// The plate later drops into a recess in the speaker block's floor. Two open ledges on
// opposite edges take latches: the ledge face is only 2 mm above the plate's underside, so
// the latch arms must hang DOWN from a root high on the block's wall (a floor-rooted arm
// would be far too stiff that close to its root). Feet go on the speaker block, not here.
// Prints flat, top up, no supports.
//
// part = "plate" (default) | "assembly" (plate + a speaker stand-in, for pictures)

part = "plate";
fix = "peg";        // "peg" (hot glue) or "screw" (pilot holes)

plate = 110;        // square plate side
plate_t = 4;
corner_r = 8;
hole_sp = 84 / sqrt(2);  // 59.40: the datasheet's 84 mm hole circle as a square
post_od = 8;
post_out = 2.5;     // posts sit this far outward of the holes (diagonally): their inner edge is at
                    // r = 40.5, clear of the 39 mm basket rim even with the speaker shifted in its slots
post_h = 30;        // above the plate: the speaker is 25 mm deep overall, so 5 mm to spare
gusset = 3;         // fillet cone at each post's foot
peg_d = 2.8;        // the slot can be as small as 4.5 x 3.5 mm: 0.7 mm play at worst
peg_h = 4;          // the tab is ~1 mm thick: 3 mm sticks up for the glue
groove_z = 1.8;     // V-groove (above the post top) that locks the glue blob on
groove_d = 2.0; groove_h = 0.8;   // 45 deg faces both ways: no flat overhang to print
post_bore = 2.2;    // fix = "screw": pilot for a small self-tapping screw, 2.5 mm at most:
                    // with the posts offset outward only ~0.4 mm of wall remains on the outside
bore_depth = 10;

ledge_w = 20;       // open ledges on two opposite edges for the floor's latches
ledge_in = 3;       // how far in from the edge
ledge_d = 2;        // how far down (2 mm of plate remains under it)

spk = 78; spk_depth = 25; tab_t = 1; spk_slot = [5, 4];

$fn = 48;
eps = 0.01;

module rounded_square(s, r) {
  offset(r) square(s - 2 * r, center = true);
}

module plate() {
  difference() {
    union() {
      linear_extrude(plate_t) rounded_square(plate, corner_r);
      for (x = [-1, 1], y = [-1, 1]) {
        h = [x * hole_sp / 2, y * hole_sp / 2];
        p = h + [x, y] * post_out / sqrt(2);
        translate([p[0], p[1], 0]) {
          cylinder(d = post_od, h = plate_t + post_h);
          translate([0, 0, plate_t - eps]) cylinder(d1 = post_od + 2 * gusset, d2 = post_od, h = gusset);
        }
        if (fix == "peg") translate([h[0], h[1], plate_t + post_h - eps]) difference() {
          union() {
            cylinder(d = peg_d, h = peg_h - 0.5 + eps);
            translate([0, 0, peg_h - 0.5]) cylinder(d1 = peg_d, d2 = peg_d - 0.8, h = 0.5);  // eased tip
          }
          // V-groove: set glue fills it and is trapped under its upper face
          translate([0, 0, groove_z]) difference() {
            cylinder(d = peg_d + 1, h = groove_h);
            cylinder(d1 = peg_d, d2 = groove_d, h = groove_h / 2 + eps);
            translate([0, 0, groove_h / 2]) cylinder(d1 = groove_d, d2 = peg_d, h = groove_h / 2);
          }
        }
      }
    }
    if (fix == "screw") for (x = [-1, 1], y = [-1, 1])
      translate([x * hole_sp / 2, y * hole_sp / 2, plate_t + post_h - bore_depth]) cylinder(d = post_bore, h = bore_depth + eps);
    // latch ledges: open to the edge, cut down from the top
    for (s = [-1, 1])
      translate([s > 0 ? plate / 2 - ledge_in : -plate / 2 - eps, -ledge_w / 2, plate_t - ledge_d])
        cube([ledge_in + eps, ledge_w, ledge_d + eps]);
  }
}

module speaker_standin() {  // for pictures and the clearance check
  z = plate_t + post_h;
  color("DimGray") translate([0, 0, z]) difference() {
    linear_extrude(tab_t) rounded_square(spk, 4);
    for (x = [-1, 1], y = [-1, 1]) translate([x * hole_sp / 2, y * hole_sp / 2, -eps]) cube([spk_slot[0], spk_slot[1], 3], center = true);
    cylinder(d = 70, h = 3);
  }
  color("Silver") translate([0, 0, z - (spk_depth - tab_t)]) {
    cylinder(d = 32, h = 8);                                                       // magnet
    translate([0, 0, 8]) cylinder(d1 = 34, d2 = 78, h = spk_depth - tab_t - 8);    // basket, worst case: the full 78 at the rim
  }
}

if (part == "assembly") { color("WhiteSmoke") plate(); speaker_standin(); }
else if (part == "plate") plate();
