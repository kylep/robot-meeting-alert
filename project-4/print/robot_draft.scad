// LOOSE DRAFT of the whole desk robot, for Kyle's review only: not for printing.
// Three modules: speaker block (base), servo block (neck), head. Sizes are first guesses
// around the real parts (screen 55.5 x 98, speaker 77.8 square, servos 22.6 x 12.2).
//
// part = "assembly" | "exploded"; pan, tilt in degrees.

part = "assembly";
pan = 0;
tilt = 0;

W = "WhiteSmoke"; B = [0.13, 0.13, 0.15]; G = "SlateGray";
$fn = 64;
eps = 0.01;

// ---- speaker block (base)
base_w = 118; base_top = 92; base_h = 52; wall = 2;
module speaker_block() {
  color(W) difference() {
    hull() {
      translate([0, 0, 2]) linear_extrude(1) offset(8) square(base_w - 16, center = true);
      translate([0, 0, base_h - 1]) linear_extrude(1) offset(8) square(base_top - 16, center = true);
    }
    hull() {
      translate([0, 0, 4]) linear_extrude(1) offset(6) square(base_w - 16 - 2 * wall, center = true);
      translate([0, 0, base_h - 3]) linear_extrude(1) offset(6) square(base_top - 16 - 2 * wall, center = true);
    }
    // grille slots on the sides, knob + button + LED on the front-right
    for (a = [90, 270], i = [-2 : 2]) rotate([0, 0, a]) translate([i * 9, 0, 20]) rotate([90, 0, 0])
      linear_extrude(80) hull() { circle(d = 3); translate([0, 18]) circle(d = 3); }
    translate([28, -60, 16]) rotate([90, 0, 0]) cylinder(d = 7, h = 10, center = true);    // amp knob
    translate([12, -60, 30]) rotate([90, 0, 0]) cylinder(d = 7, h = 10, center = true);    // button
    translate([12, -60, 40]) rotate([90, 0, 0]) cylinder(d = 5, h = 10, center = true);    // LED
  }
  color(B) {  // feet and the bayonet ring on top
    for (x = [-1, 1], y = [-1, 1]) translate([x * 46, y * 46, 0]) cylinder(d = 14, h = 2.2);
    translate([0, 0, base_h]) difference() { cylinder(d = 76, h = 4); translate([0, 0, -eps]) cylinder(d = 62, h = 5); }
  }
  color("Gold") translate([28, -60, 16]) rotate([90, 0, 0]) cylinder(d = 6, h = 8);         // knob
  color("Red") translate([12, -58, 40]) rotate([90, 0, 0]) sphere(d = 4.5);                  // LED
  color(B) translate([12, -59, 30]) rotate([90, 0, 0]) cylinder(d = 6, h = 3);               // button
  color(G) translate([0, 0, 6]) {                                                            // speaker inside
    for (x = [-1, 1], y = [-1, 1]) translate([x * 30, y * 30, 0]) cylinder(d = 8, h = 30);
    translate([0, 0, 30]) linear_extrude(1.5) offset(4) square(70, center = true);
  }
  color(B) translate([-20, 59, 20]) cube([10, 2, 6]);                                        // power switch (back)
}

// ---- servo block (neck): fixed collar with the pan servo, turntable + yoke on top
neck_d = 70; neck_h = 30;
module servo_block_fixed() {
  color(B) difference() {
    union() {
      cylinder(d1 = 74, d2 = 66, h = neck_h);
      translate([0, 0, -4]) cylinder(d = 61, h = 4);  // bayonet spigot into the base ring
    }
    translate([0, 0, 3]) cylinder(d1 = 70, d2 = 62, h = neck_h);
  }
  color(G) translate([-6, -11.3, 6]) cube([12.2, 22.6, 22]);  // pan servo, shaft up the middle
}
yoke_w = 64; yoke_h = 46;
module servo_block_moving() {
  color(W) {
    cylinder(d = 64, h = 5);                                    // turntable (rides on the collar's rim)
    for (s = [-1, 1]) translate([s * (yoke_w / 2 - 3) - 3, -12, 5]) cube([6, 24, yoke_h - 5]);  // yoke arms
  }
  color(G) translate([yoke_w / 2 - 6 - 22, -6, yoke_h - 12]) cube([22, 12.2, 22.6]);  // tilt servo (on one arm)
  color("Orange") translate([-(yoke_w / 2) - 1, 0, yoke_h - 6]) rotate([0, 90, 0]) cylinder(d = 4, h = 8);  // pivot pin
}

// ---- head
head_w = 124; head_h = 116; head_d = 46;
module head_shell() {
  // hex-ish front outline with two ear bumps
  module outline() {
    hull() for (p = [[-38, 58], [38, 58], [62, 18], [62, -30], [40, -58], [-40, -58], [-62, -30], [-62, 18]])
      translate(p) circle(r = 6);
  }
  color(W) difference() {
    rotate([90, 0, 0]) linear_extrude(head_d, center = true) outline();
    rotate([90, 0, 0]) linear_extrude(head_d - 4, center = true) offset(-2) outline();
    translate([0, -head_d / 2, 0]) cube([52, 8, 76], center = true);   // screen window
  }
  color(B) {  // front bezel ring and ears
    translate([0, -head_d / 2 - 1, 0]) rotate([90, 0, 0]) linear_extrude(2, center = true)
      difference() { offset(3) square([52, 76], center = true); square([52, 76], center = true); }
    for (s = [-1, 1]) translate([s * 46, 0, 62]) rotate([0, s * -25, 0]) scale([1, 0.6, 1]) sphere(d = 22);
  }
  color([0.05, 0.08, 0.12]) translate([0, -head_d / 2 + 1, 0]) cube([49, 1, 73.5], center = true);     // screen
  color("DarkSlateGray") translate([-40, -head_d / 2 - 0.5, -6]) cube([12, 1, 40], center = true);      // radar window
  color(B) translate([40, -head_d / 2 + 6, -6]) cube([16, 14, 50], center = true);                      // camera slot
  color("Black") translate([40, -head_d / 2 - 1.5, 10]) rotate([90, 0, 0]) cylinder(d = 7, h = 1, center = true);  // lens
  for (p = [[-62, 0, 0], [62, 0, 0], [-40, -head_d / 2, -38]])                                           // mics L, R, C
    color("Silver") translate(p) rotate(p[0] == -40 ? [90, 0, 0] : [0, 90, 0]) cylinder(d = 5, h = 2, center = true);
  color(B) translate([0, 4, 64]) cylinder(d = 2.5, h = 60);                                              // radio antenna
  color("ForestGreen") translate([0, head_d / 2 - 6, 0]) cube([70, 2, 50], center = true);               // Pico board, back
}

module robot(ex = 0) {
  speaker_block();
  translate([0, 0, base_h + 4 + ex]) {
    servo_block_fixed();
    translate([0, 0, neck_h + ex * 0.6]) rotate([0, 0, pan]) {
      servo_block_moving();
      translate([0, 0, yoke_h - 6 + head_h / 2 - 6 + ex]) rotate([tilt, 0, 0]) head_shell();
    }
  }
}

if (part == "exploded") robot(35); else robot(0);
