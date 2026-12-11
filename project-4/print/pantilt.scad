// Pan-tilt head for two DFRobot 9 g micro servos (DF9GMS / SG90 size).
// Three printed parts, no supports needed:
//   base    - holds the pan servo upright; screws down through four corner holes
//   yoke    - sits on the pan servo's fin (horn) and holds the tilt servo on its side
//   bracket - a U over the tilt servo: one arm on the servo's fin, the other on an M3
//             bolt through the yoke's rear post, with the camera shelf on top
// Print the fit-test coupon first (part = "coupon"): a slice of the servo pocket and
// one fin recess. If a servo or fin is tight or loose, change the numbers below.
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
cable_w = 5;    // servo ribbon is about 3.8 wide
cable_d = 1.5;  // and about 1.2 thick
horn_cl = 0.2;      // gap around the fin, each side

// ---- parts ----
plate_t = 3;                    // base plate
base_w = 60; base_d = 40;
block_wall_x = 6.8;             // block ends: room for the ear screws
block_wall_y = 3.4;
yoke_t = 4.5;                   // yoke floor
servo_lift = 3.5;               // tilt servo sits this far above the yoke floor (screw heads under it)
wall_t = 5;                     // uprights the tilt servo's ears screw to
arm_t = 4.5;                    // bracket's upright plate
shelf_h = 22;                   // shelf underside above the tilt shaft
shelf_t = 3;
shelf_w = 32;
// far-side pivot: an M3 bolt screws into the bracket's rear arm and turns in the yoke's post
pivot_hole_d = 3.4;             // the bolt turns in this
pivot_thread_d = 2.8;           // the bolt cuts its own thread in this
post_t = 4;                     // yoke's rear post
post_gap = 6;                   // tilt servo's bottom to the post: room for the bolt's tip (M3 x 12 to 16)
rear_arm_t = 4;
arm_gap = 2.5;                  // post to rear arm: free play along the shaft, so nothing can wedge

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
      // the cable leaves through either end
      translate([-bl / 2 - eps, -3, plate_t]) cube([bl + 2 * eps, 6, 9]);
      // a groove down each end wall: the cable rides in it while the servo is lowered in
      for (s = [-1, 1]) translate([s * (pocket_l / 2 + cable_d / 2 - eps), 0, plate_t + (ear_z + eps) / 2 + eps])
        cube([cable_d + 2 * eps, cable_w, ear_z + 2 * eps], center = true);
      for (s = [-1, 1]) translate([s * hole_sp / 2, 0, plate_t + ear_z - 10]) cylinder(d = pilot_d, h = 10 + eps);
    }
    for (sx = [-1, 1], sy = [-1, 1])
      translate([sx * (base_w / 2 - 5), sy * (base_d / 2 - 5), -eps]) cylinder(d = 3.4, h = plate_t + 2 * eps);
  }
}

yoke_x0 = -shaft_x - ear_span / 2 - 1.5;
yoke_x1 = 20;
yoke_y0 = post_y0;
yoke_y1 = arm_y - 1.5;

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
      // rear post: carries the far end of the bracket on a bolt
      translate([0, post_y1, 0]) rotate([90, 0, 0]) linear_extrude(post_t) hull() {
        translate([-13, yoke_t - eps]) square([26, eps]);
        translate([0, axis_z]) circle(d = 13);
      }
    }
    horn_cuts(yoke_t);
    for (s = [-1, 1]) translate([-shaft_x + s * hole_sp / 2, wall_front + eps, axis_z])
      rotate([90, 0, 0]) cylinder(d = pilot_d, h = wall_t + 9);
    translate([0, post_y1 + eps, axis_z]) rotate([90, 0, 0]) cylinder(d = pivot_hole_d, h = post_t + 2 * eps);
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
  }
}

module coupon() {  // the base's servo block on its own (pocket, cable grooves, notch) + one fin recess
  bl = pocket_l + 2 * block_wall_x;
  bw = pocket_w + 2 * block_wall_y;
  translate([shaft_x, 0, -plate_t]) intersection() {
    base();
    translate([-shaft_x - bl / 2, -bw / 2, plate_t]) cube([bl, bw, ear_z + 1]);
  }
  translate([0, bw / 2 + 10, 0]) difference() {
    translate([-20, -7, 0]) cube([40, 14, yoke_t]);
    translate([0, 0, yoke_t]) mirror([0, 0, 1]) horn_cuts(yoke_t);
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
  translate([66, 44, 0]) coupon();
}
