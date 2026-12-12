// Speaker mount plate: the first print of the final desk robot (see docs/design.md 2.2b and
// the build plan). The Adafruit 3" speaker (product 1314: 77.8 mm square frame, ~25.5 mm deep,
// 4 tabs on a 60 mm square) sits cone-up on four hollow posts 60 mm tall, leaving ~34 mm under
// its magnet for the electronics tray. The plate later drops into a recess in the speaker
// block's floor; two floor hooks pass up through the edge slots and catch in the recesses.
// Prints flat, top up, no supports.
//
// part = "plate" (default) | "assembly" (plate + a speaker stand-in, for pictures)

part = "plate";

plate = 110;        // square plate side
plate_t = 4;
corner_r = 8;
hole_sp = 60;       // speaker tab spacing (Kyle's measurement; Adafruit spec agrees)
post_od = 9;
post_bore = 2.6;    // an M3 screw cuts its own thread through the speaker tab; or glue
bore_depth = 12;
post_h = 60;        // above the plate (Kyle: "6cm up"): ~34 mm under the 25.5 mm-deep magnet for the electronics tray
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

spk = 77.8; spk_depth = 25.5; tab_t = 1.5;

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
        translate([0, 0, plate_t - eps]) cylinder(d1 = post_od + 2 * gusset, d2 = post_od, h = gusset);
      }
    }
    for (x = [-1, 1], y = [-1, 1])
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
    for (x = [-1, 1], y = [-1, 1]) translate([x * hole_sp / 2, y * hole_sp / 2, -eps]) cylinder(d = 3.5, h = 3);
    cylinder(d = 70, h = 3);
  }
  color("Silver") translate([0, 0, z - (spk_depth - tab_t)]) {
    cylinder(d = 38, h = 12);
    translate([0, 0, 12]) cylinder(d1 = 40, d2 = 72, h = spk_depth - tab_t - 12);
  }
}

if (part == "assembly") { color("WhiteSmoke") plate(); speaker_standin(); }
else plate();
