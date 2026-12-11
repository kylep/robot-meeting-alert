// Pan-tilt head for two DFRobot 9 g micro servos (DF9GMS / SG90 size).
// Three printed parts, no supports needed:
//   base    - holds the pan servo upright; screws down through four corner holes
//   yoke    - sits on the pan servo's fin (horn) and holds the tilt servo on its side
//   bracket - a U over the tilt servo: one arm on the servo's fin, the other on an M3
//             bolt through the yoke's rear post, with the camera shelf on top
// Print the fit-test coupon first (part = "coupon"): the base's servo block on its own.
// If the servo is tight or loose in it, change the numbers below.
//
//   openscad -D 'part="plate"' -o pantilt.stl pantilt.scad
//
// Servo numbers are from DFRobot's dimension drawing (SER0006).

part = "assembly";  // assembly | plate | base | yoke | bracket | coupon | clash_tilt | clash_pan
tilt = 0;           // degrees, assembly and clash views
pan = 0;

// ---- servo ----
body_l = 22.6;      // case length
body_w = 12.2;      // case width
ear_span = 32.2;    // tip to tip across the mounting ears
ear_t = 2.5;        // ear thickness
ear_z = 16;         // case bottom to the underside of the ears
top_h = 8.3;        // top of the ears to the top of the case
shaft_h = 3.2;      // shaft above the case
shaft_off = 5.8;    // shaft centre from the near end of the case
hole_sp = 27.8;     // between the two ear screw holes
pilot_d = 1.6;      // hole the ear screws cut their own thread into

// ---- fin (the double-arm horn from the servo's bag) ----
horn_len = 34.4;    // tip to tip (measured: about 34)
horn_hub_d = 8.0;   // round middle (measured)
horn_tip_d = 5.0;   // width at the tips (not measured yet)
horn_t = 2.0;       // recess depth (arm thickness + a little)
horn_rise = 1.0;    // fin's top above the shaft's tip once pressed on

// ---- fit ----
cl = 0.3;           // gap around the servo case, each side
cable_w = 5.5;      // slot for the servo's ribbon (about 3.8 wide)
horn_cl = 0.2;      // gap around the fin, each side
fin_screw = 8;      // length (under the head) of the screws driven into a fin's arms. The plastic over each
                    // fin is this minus 2, so the screw bites 2 mm into the fin and stops short of the servo
                    // case behind it. Use screws of this length: shorter ones won't reach the fin.
horn_rot = 20;      // pan fin's angle in the yoke floor: keeps both of its screws clear of the uprights

// ---- parts ----
plate_t = 3;                    // base plate
base_w = 60; base_d = 40;
block_wall_x = 6.8;             // block ends: room for the ear screws
block_wall_y = 3.4;
yoke_t = 4.5;                   // yoke floor
servo_lift = max(5.5, fin_screw - 2 - (yoke_t - horn_t) + 3);  // tilt servo above the yoke floor: fin screw heads sit under it
wall_t = 5;                     // uprights the tilt servo's ears screw to
arm_t = fin_screw - 2 + horn_t;                 // bracket's upright plate
fin_pad = fin_screw - 2 - (yoke_t - horn_t);    // rib on the yoke floor over the pan fin
shelf_h = 26;                   // shelf underside above the tilt shaft
shelf_t = 3;
shelf_w = 32;
// far-side pivot: an M3 bolt screws into the bracket's rear arm and turns in the yoke's post
pivot_hole_d = 4.0;             // the bolt turns in this (a slot this tall: half a mm of give up and down)
pivot_slot = 3;                 // and this much longer sideways: the shaft's exact place along the case isn't known
pivot_thread_d = 2.8;           // the bolt cuts its own thread in this
post_t = 4;                     // yoke's rear post
post_gap = 7;                   // tilt servo's bottom to the post: room for the bolt's tip (M3 x 16; a 20 can touch the servo)
rear_arm_t = 4;
arm_gap = 6;                    // post to rear arm: free play along the shaft, and room to slide the bracket on

$fn = 48;
eps = 0.01;

pocket_l = body_l + 2 * cl + 0.2;
pocket_w = body_w + 2 * cl;
shaft_x = body_l / 2 - shaft_off;      // shaft centre from the case centre
case_top = ear_z + ear_t + top_h;      // case height without the shaft
yoke_z = plate_t + case_top + shaft_h + horn_rise - horn_t;  // yoke floor underside, base frame
axis_z = yoke_t + servo_lift + pocket_w / 2;                 // tilt shaft above the yoke underside
wall_front = -0.5;                                           // y of the face the ears sit on
arm_y = wall_front + ear_t + top_h + shaft_h + horn_rise - horn_t;  // bracket plate's back face
post_y1 = wall_front - ear_z - post_gap;   // post's front face
post_y0 = post_y1 - post_t;
rear_y1 = post_y0 - arm_gap;               // rear arm's front face
rear_y0 = rear_y1 - rear_arm_t;
shelf_len = arm_y + arm_t - rear_y0;
shelf_pilots = [for (x = [-11, 0, 11], y = [-17, 0]) [x, y]];  // from the shelf's middle; -17 leaves an M3 nut flat ahead of the rear fillet

module servo() {  // origin: centre of the case bottom, shaft up
  color("RoyalBlue") {
    translate([-body_l / 2, -body_w / 2, 0]) cube([body_l, body_w, case_top]);
    translate([-ear_span / 2, -body_w / 2, ear_z]) cube([ear_span, body_w, ear_t]);
  }
  color("white") translate([shaft_x, 0, case_top]) cylinder(d = 4.8, h = shaft_h);
}

module horn2d(extra = 0) {
  hull() {
    circle(d = horn_hub_d + 2 * extra);
    for (s = [-1, 1]) translate([s * (horn_len - horn_tip_d) / 2, 0]) circle(d = horn_tip_d + 2 * extra);
  }
}

// Cuts for a fin lying along x, sunk into the face at z = 0 (cutting upward):
// the recess, a middle hole for the hub and its screw, and two slots for screws into the arms.
// slope > 0 leans one long wall of the recess over at 45 degrees (toward +y), so it
// prints without support when the recess is cut into an upright wall.
module horn_cuts(through, slope = 0) {
  translate([0, 0, -eps]) linear_extrude(horn_t + eps) horn2d(horn_cl);
  if (slope > 0) hull() {
    translate([0, 0, horn_t - eps]) linear_extrude(eps) horn2d(horn_cl);
    translate([0, slope, -eps]) linear_extrude(eps) horn2d(horn_cl);
  }
  translate([0, 0, -eps]) cylinder(d = horn_hub_d + 0.6, h = through + 2 * eps);
  for (s = [-1, 1]) hull() for (r = [6.5, 14])
    translate([s * r, 0, -eps]) cylinder(d = 2.2, h = through + 2 * eps);
}

module base() {
  bl = pocket_l + 2 * block_wall_x;
  bw = pocket_w + 2 * block_wall_y;
  difference() {
    union() {
      translate([-base_w / 2, -base_d / 2, 0]) cube([base_w, base_d, plate_t]);
      translate([-shaft_x - bl / 2, -bw / 2, 0]) cube([bl, bw, plate_t + ear_z]);
    }
    translate([-shaft_x, 0, 0]) {
      // open right through the floor: the servo hangs by its ears, so its exact height doesn't matter
      translate([-pocket_l / 2, -pocket_w / 2, -eps]) cube([pocket_l, pocket_w, plate_t + ear_z + 2 * eps]);
      // The cable leaves the case at the bottom of the end away from the shaft (seen on the real
      // servo). That end wall has a slot open to the top, so the cable just drops in with the
      // servo; no screw at that end.
      // It also runs through the plate and out to its edge: the servo's real height below the
      // ears isn't known, so the cable may sit lower than the drawing says.
      translate([-pocket_l / 2 + eps - base_w, -cable_w / 2, -eps]) cube([base_w, cable_w, plate_t + ear_z + 2 * eps]);
      // one ear screw, at the shaft end
      translate([hole_sp / 2, 0, plate_t + ear_z - 10]) cylinder(d = pilot_d, h = 10 + eps);
    }
    for (sx = [-1, 1], sy = [-1, 1])
      translate([sx * (base_w / 2 - 5), sy * (base_d / 2 - 5), -eps]) cylinder(d = 3.4, h = plate_t + 2 * eps);
  }
}

yoke_x0 = -shaft_x - ear_span / 2 - 1.5;
yoke_x1 = 20;
yoke_y0 = post_y0;
yoke_y1 = arm_y - 3.5;   // floor stops short of the bracket's front arm, even if the fin sits 2 mm back

module yoke() {  // origin: on the pan shaft's line, z = 0 at the floor's underside
  up_h = servo_lift + pocket_w;
  difference() {
    union() {
      translate([yoke_x0, yoke_y0, 0]) cube([yoke_x1 - yoke_x0, yoke_y1 - yoke_y0, yoke_t]);
      // two uprights with a gap between them: the tilt servo drops in from above
      for (x = [[yoke_x0, -shaft_x - pocket_l / 2], [-shaft_x + pocket_l / 2, -shaft_x + ear_span / 2 + 1.5]]) {
        translate([x[0], wall_front - wall_t, yoke_t - eps]) cube([x[1] - x[0], wall_t, up_h]);
        hull() {  // brace behind each upright
          translate([x[0], wall_front - wall_t, yoke_t - eps]) cube([x[1] - x[0], eps, up_h]);
          translate([x[0], wall_front - wall_t - 8, yoke_t - eps]) cube([x[1] - x[0], 8, eps]);
        }
      }
      // rib over the pan fin, so a fin_screw's tip can't reach the pan servo
      rotate([0, 0, horn_rot]) hull() for (s = [-1, 1]) translate([s * 14, 0, yoke_t - eps]) cylinder(d = 7, h = fin_pad);
      // rear post: carries the far end of the bracket on a bolt
      translate([0, post_y1, 0]) rotate([90, 0, 0]) linear_extrude(post_t) hull() {
        translate([-13, yoke_t - eps]) square([26, eps]);
        translate([0, axis_z]) circle(d = 13);
      }
    }
    rotate([0, 0, horn_rot]) horn_cuts(yoke_t + fin_pad);
    for (s = [-1, 1]) translate([-shaft_x + s * hole_sp / 2, wall_front + eps, axis_z])
      rotate([90, 0, 0]) cylinder(d = pilot_d, h = wall_t + 9);
    hull() for (s = [-1, 1]) translate([s * pivot_slot / 2, post_y1 + eps, axis_z]) rotate([90, 0, 0])
      cylinder(d = pivot_hole_d, h = post_t + 2 * eps);
  }
}

module bracket() {  // origin: on the tilt shaft's line, at the yoke's y = 0
  difference() {
    union() {
      translate([0, arm_y + arm_t, 0]) rotate([90, 0, 0]) linear_extrude(arm_t) hull() {
        circle(d = 14);
        for (s = [-1, 1]) translate([s * (horn_len - horn_tip_d) / 2, 0]) circle(d = 9);
        translate([-shelf_w / 2, 12]) square([shelf_w, shelf_h + shelf_t - 12]);
      }
      translate([-shelf_w / 2, rear_y0, shelf_h]) cube([shelf_w, shelf_len, shelf_t]);
      // rear arm: hangs behind the yoke's post
      translate([0, rear_y1, 0]) rotate([90, 0, 0]) linear_extrude(rear_arm_t) hull() {
        circle(d = 13);
        translate([-shelf_w / 2, 12]) square([shelf_w, shelf_h + shelf_t - 12]);
      }
      // fillets under the shelf where it meets each arm
      translate([-shelf_w / 2, arm_y, shelf_h]) rotate([0, 90, 0]) linear_extrude(shelf_w)
        polygon([[0, 0], [5, 0], [0, -5]]);
      translate([-shelf_w / 2, rear_y1, shelf_h]) rotate([0, 90, 0]) linear_extrude(shelf_w)
        polygon([[0, 0], [5, 0], [0, 5]]);
    }
    // fin recess in the front arm's back face, arms level: nothing hangs below to hit
    // the pan servo. The bracket prints shelf-down, so the recess's upper wall is sloped.
    translate([0, arm_y, 0]) rotate([-90, 0, 0]) horn_cuts(arm_t, horn_t);
    translate([0, rear_y1 + eps, 0]) rotate([90, 0, 0]) cylinder(d = pivot_thread_d, h = rear_arm_t + 2 * eps);
    // shelf: slots for zip ties or a strap, and two screw holes
    yc = (arm_y + arm_t + rear_y0) / 2;
    for (sx = [-1, 1], y = [-12, 6]) hull() for (dy = [0, 6])
      translate([sx * 11, yc + y + dy, shelf_h - eps]) cylinder(d = 3, h = shelf_t + 2 * eps);
    for (y = [-9, 9]) translate([0, yc + y, shelf_h - eps]) cylinder(d = 3.4, h = shelf_t + 2 * eps);
    // spare pilot holes for mounting something bigger: an M3 or a small wood screw cuts
    // its own thread, or drill them out. Kept clear of the fillets at both ends.
    // A screw may stick out at most 5 mm below the shelf: longer ones hit the yoke at full tilt.
    for (p = shelf_pilots) translate([p[0], yc + p[1], shelf_h - eps])
      cylinder(d = pivot_thread_d, h = shelf_t + 2 * eps);
  }
}

module coupon() {  // the base's servo block on its own, with the plate under it
  bl = pocket_l + 2 * block_wall_x;
  bw = pocket_w + 2 * block_wall_y;
  translate([shaft_x, 0, 0]) intersection() {
    base();
    translate([-shaft_x - bl / 2, -bw / 2, 0]) cube([bl, bw, plate_t + ear_z + 1]);
  }
}

module head(a) {  // everything the pan servo turns
  translate([0, 0, yoke_z]) {
    yoke();
    translate([-shaft_x, wall_front - ear_z, axis_z]) rotate([-90, 0, 0]) servo();
  }
  translate([0, 0, yoke_z + axis_z]) rotate([0, a, 0]) bracket();
}

if (part == "assembly") {
  color("DimGray") base();
  translate([-shaft_x, 0, plate_t]) servo();
  rotate([0, 0, pan]) {
    translate([0, 0, yoke_z]) {
      color("Orange") yoke();
      translate([-shaft_x, wall_front - ear_z, axis_z]) rotate([-90, 0, 0]) servo();
    }
    color("SeaGreen") translate([0, 0, yoke_z + axis_z]) rotate([0, tilt, 0]) bracket();
  }
} else if (part == "clash_tilt") {  // the bracket against the yoke and tilt servo
  intersection() {
    translate([0, 0, yoke_z]) {
      yoke();
      translate([-shaft_x, wall_front - ear_z, axis_z]) rotate([-90, 0, 0]) servo();
    }
    translate([0, 0, yoke_z + axis_z]) rotate([0, tilt, 0]) bracket();
  }
} else if (part == "clash_pan") {  // the turning head against the base and pan servo
  intersection() {
    union() { base(); translate([-shaft_x, 0, plate_t]) servo(); }
    rotate([0, 0, pan]) head(tilt);
  }
} else if (part == "base") {
  base();
} else if (part == "yoke") {
  yoke();
} else if (part == "bracket") {
  translate([0, 0, shelf_h + shelf_t]) rotate([180, 0, 0]) bracket();
} else if (part == "coupon") {
  coupon();
} else if (part == "plate") {
  base();
  translate([58, 0, 0]) yoke();
  translate([0, 58, shelf_h + shelf_t]) rotate([180, 0, 0]) bracket();
}
