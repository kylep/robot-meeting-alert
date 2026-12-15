// Speaker block ("base unit") of the desk robot: the design Claude and astra (gpt-6.3-astra)
// agreed on, 2026-12-12. See speaker-block-note.md beside this file.
//
// z = 0 is the table. The printed white speaker plate (speaker_base.scad) sits in a recess in
// the tray floor. Black PLA. Parts, each printed separately:
//   tray        floor + walls + Kyle's flat 15 mm ring, panel rails, clip pockets, card guides
//   baffle      flat flange clamped between tray and crown; a funnel down to the speaker rim
//   crown       grille band + top deck (header, guide sockets, latch slots); prints deck-down
//   front       slide-in panel: volume knob, push-to-talk button, LED
//   back        slide-in panel: USB-C breakout pocket + slide switch socket (measured 2026-12-15)
//   plate_clip  x2, flat-printed springs that hold the plate down (replaceable)
//   crown_clip  x4, flat-printed springs that hold the crown on (replaceable)
//   cap         push-to-talk button cap
// part = "assembly" | "exploded" | "section" | "wires_view" | <a part> | "<part>_print"
part = "assembly";
hide_top = false;
explode = 0;

$fn = 48;
eps = 0.01;

// ---------- footprint ----------
W = 126; D = 137; R = 10; wall = 2.5;
iw = W / 2 - wall;                 // 60.5 inner half-width (x)
id = D / 2 - wall;                 // 66   inner half-depth (y)
ring = 15; ring_t = 3;             // Kyle: "a 1.5cm ring around it that's just flat"

// ---------- plate + speaker (from speaker_base.scad, already printed) ----------
floor_t = 3; recess = 1.5;
zp = floor_t - recess;             // plate underside 1.5
plate = 110; plate_cl = 0.4;                  // the printed plate may have some elephant foot
ledge_z = zp + 2;                  // the plate's latch ledge face
flange_top = zp + 35;              // speaker frame flange top 36.5
foam = 1.2;                        // compressed foam gasket on the speaker rim

// ---------- baffle ----------
// Kyle measured (2026-12-12): the ring round the cone is 75.5 across and rises ~1 mm above the
// 78 mm frame, so nothing may press on the frame top. The funnel ends in a sleeve that drops 2.5 mm
// around the frame edge with sleeve_cl clearance (relieved round the posts): a narrow slit, not an open gap
// (a ~3 mm foam strip inside the sleeve seals it later, build-plan section 11).
// Frame outline: Kyle measured 78 across the middle of a side and 45-47 mm from the centre to a
// corner ear (2026-12-12); the photo shows straight sides and angled corners. A chamfered square reaching 47 bounds the body,
// the ears and the shoulders between them, so the sleeve always seats; where the real frame is
// smaller the gap is wider (foam later, build-plan section 11).
frame_w = 78; frame_reach = 47;    // chamfered square: straight sides, corners cut at 47 from the centre
sleeve_cl = 2.1;                    // > worst-case shift (~1.3) + frame tolerance
throat_z = flange_top - 2.5;        // 34.0: 2.5 down round the frame edge; relieved round the posts
sleeve_top = flange_top + 1.2;      // 37.7: clears the ring (+1) with 0.2 spare
top_open = 104; top_r = 26;        // funnel mouth at the flange
fun_t = 2.4;
split = 61.7;                      // tray top = baffle flange underside
bfl_t = 2;
crown_z = split + bfl_t;           // 63.7

// ---------- crown ----------
deck_t = 3; deck_top = 82;
slot_w = 3; slot_pitch = 5.2; slot_z0 = crown_z + 2.3; slot_h = 12.5;
// stage-above interface (astra's dock): asymmetric guides, 1x13 header, latch slots
guides = [[-26, 22, 8.5], [26, 22, 6.5]];   // sockets for 8 and 6 mm guide posts
guide_depth = 17.2;                // 16 usable (1.2 floor): >= 9 mm of guidance before 6 mm of pin engagement
hdr_n = 13; hdr_y = 34; hdr_len = hdr_n * 2.54;
// Kyle, white fit test (2026-12-13): cutting a female strip close to 13 makes pin 13 fall out, so
// the slot is 35 long: pin 1's factory-cut end goes against the left end wall (that locates it;
// hot-glue it there, hard left, plus a dab under it: nothing else stops it sliding right),
// the rough cut end with a part 14th position goes right. The pins barely clear the floor, so the
// floor under the header is 0.4 (two layers), was 0.8.
hdr_slot = 35; hdr_floor = 0.4;
hdr_face = deck_top;               // female header top face, flush with the deck (the cap sits on top)
latch_slots = [[-32, -12], [32, -12]];

// ---------- panels ----------
pw = 52; pt = 2.4; pz0 = 5; pcl = 0.25;
pcl_t = 0.12;                      // groove play each side of the panel; 0.25 was ~0.3 loose on the white fit test (2026-12-13)
win = 23;                          // window half-width; grooves reach 3.3 further
p_out = D / 2 - 1;                 // panel outer face sits 1 mm inside the wall face
rail_x0 = win; rail_x1 = win + 7;  // rail blocks behind the wall at each side of a window

// front panel layout (x across the face, z height)
knob = [-14, 21];                  // pot axis: assumed 6.5 above a 1.6 PCB; ~5.7 from its left edge (photo)
knob_edge = 5.7;
btn = [16, 21];
btn_bore = 6.5;                    // cap flange 1 + travel 0.6 + switch 3.2 + glue room
led = [16, 42];
led_depth = 7.6;                   // outer face to the tube's back end (the LED flange stops there)
amp_pcb_z = knob[1] - 6.5 - 1.6;   // 12.9

// ---------- clips ----------
pc_y = 7.7;                        // plate clip half-width
cc_y = [-35, 35];                  // crown clip positions on the +-x walls
cc_hw = 4.7;                       // crown clip half-width
cc_bot = 34;                       // crown clip bottom end
win_z = [41, 44.2];                // tray windows the crown clips snap into

module rrect(x, y, r) { offset(r) square([x - 2 * r, y - 2 * r], center = true); }
module outline(inset = 0) { rrect(W - 2 * inset, D - 2 * inset, max(R - inset, 1)); }
module frame2d(grow = 0) {
  offset(grow) offset(1) offset(-1) intersection() {
    square(frame_w, center = true);
    rotate(45) square(2 * frame_reach, center = true);
  }
}
module throat2d(grow = 0) { frame2d(sleeve_cl + grow); }
module mouth2d(grow = 0) { offset(grow) rrect(top_open, top_open, top_r); }
module mirror_x() { children(); mirror([1, 0, 0]) children(); }

// ================= tray =================
module panel_window(s) {  // s = -1 front, +1 back
  translate([-win, s > 0 ? id - eps : -D / 2 - eps, pz0]) cube([2 * win, wall + 2 * eps, split]);
}
module panel_rails(s) {
  mirror_x() difference() {
    translate([rail_x0, s > 0 ? id - 6 : -id - eps, floor_t - eps]) cube([rail_x1 - rail_x0, 6 + eps, split - floor_t + eps]);
    // the groove: panel thickness + clearance, cut 3.3 mm past the window edge
    translate([rail_x0 - 1, s > 0 ? p_out - pt - pcl_t : -p_out - pcl_t, pz0])
      cube([1 + 3.3, pt + 2 * pcl_t, split]);
  }
}
module groove_in_wall(s) {   // the same groove continues into the wall itself
  mirror_x() translate([rail_x0 - 1, s > 0 ? p_out - pt - pcl_t : -p_out - pcl_t, pz0]) cube([1 + 3.3, pt + 2 * pcl_t, split]);
}
module plate_clip_rail() {   // the clip's top hook rests on this; ears keep it centred
  rail_top = split - 2.4;
  translate([57.4, -pc_y - 2.3, 40]) cube([iw - 57.4 + eps, 2 * (pc_y + 2.3), rail_top - 40]);
  // 45 deg underside so the rail prints without support
  hull() { translate([57.4, -pc_y - 2.3, 40]) cube([iw - 57.4 + eps, 2 * (pc_y + 2.3), eps]); translate([iw - eps, -pc_y - 2.3, 40 - (iw - 57.4)]) cube([eps, 2 * (pc_y + 2.3), eps]); }
  for (s = [-1, 1]) translate([57.4, s > 0 ? pc_y + 0.3 : -pc_y - 2.3, rail_top - eps]) cube([iw - 57.4 + eps, 2, split - rail_top]);
}
card_len = 47; card_h = 28; card_y = 35;   // cut a perfboard to 47 x 28 (caps, divider, harness plug)
module card_guides() {       // slots 1.5 deep at both ends; the board stands on the floor
  for (s = [-1, 1]) difference() {
    translate([-iw - eps, card_y + s * (card_len / 2 - 1.5) + (s > 0 ? 0 : -3), floor_t - eps]) cube([iw - 55.5 + eps, 3, card_h + 6]);
    translate([-58.6, card_y + s * (card_len / 2 + 0.2) - (s > 0 ? 1.7 : 0), floor_t]) cube([1.95, 1.7, card_h + 7]);
  }
}
module tray() {
  difference() {
    union() {
      linear_extrude(split) outline();
      linear_extrude(ring_t) offset(ring) outline();
    }
    translate([0, 0, floor_t]) linear_extrude(split) outline(wall);
    translate([0, 0, zp]) linear_extrude(recess + eps) rrect(plate + 2 * plate_cl, plate + 2 * plate_cl, 8 + plate_cl);
    for (s = [-1, 1]) { panel_window(s); groove_in_wall(s); }
    // windows that lock the crown clips' bottom teeth (the clips stay with the tray)
    mirror_x() for (y = cc_y) translate([iw - eps, y - cc_hw - 0.2, win_z[0]]) cube([wall + 2 * eps, 2 * cc_hw + 0.4, win_z[1] - win_z[0]]);
    // push the plate up from underneath
    translate([0, 0, -eps]) cylinder(d = 16, h = floor_t + 1);
  }
  // added after hollowing so the hollow can't eat them
  for (s = [-1, 1]) panel_rails(s);
  mirror_x() plate_clip_rail();
  card_guides();
}

// ================= baffle =================
module baffle_solid(grow) {  // sleeve + funnel, grown outward by `grow`
  translate([0, 0, throat_z]) linear_extrude(sleeve_top - throat_z + 0.6) throat2d(grow);
  hull() {
    translate([0, 0, sleeve_top - 0.3]) linear_extrude(0.01) throat2d(grow - 0.3);
    translate([0, 0, split]) linear_extrude(eps) mouth2d(grow);
  }
}
// keeper behind each crown clip's bottom tooth (hangs from the baffle flange): the clip can't
// slide inward out of its windows, but its upper part is free to flex
module clip_keepers() {   // the clip's lower part is held between the wall and this keeper with
                          // 0.25 play, so it can neither slide nor tip inward. A 3 mm 45 deg lead-in
                          // at the bottom pushes a leaning clip upright as the baffle goes down.
  mirror_x() for (y = cc_y) {
    translate([51, y - cc_hw, cc_bot]) cube([3.5, 2 * cc_hw, split - cc_bot + eps]);
    hull() {
      translate([52.5, y - cc_hw, cc_bot]) cube([58.6 - 3 - 52.5, 2 * cc_hw, eps]);
      translate([52.5, y - cc_hw, cc_bot + 3]) cube([58.6 - 52.5, 2 * cc_hw, 48 - cc_bot - 3]);
      translate([52.5, y - cc_hw, cc_bot]) cube([2, 2 * cc_hw, 48 - cc_bot + (58.6 - 54.5)]);
    }
  }
}
// keeper inboard of each plate clip's upper arm: with the rail outboard it clamps the arm
// (0.15 play each side over 15 mm), so the clip can't tip its tooth off the ledge
module plate_clip_keepers() {
  mirror_x() hull() {
    translate([55.3 - 0.15 - 2, -pc_y, split - 17.4 + 2]) cube([2, 2 * pc_y, 17.4 - 2 + eps]);
    translate([55.3 - 0.15 - 2, -pc_y, split - 17.4]) cube([eps, 2 * pc_y, eps]);   // 45 deg lead-in
  }
}
// locating tabs: the flange drops 3 mm inside the tray walls so the baffle can't shift (+-0.2)
module baffle_tabs() {
  for (s = [-1, 1]) {
    translate([s > 0 ? iw - 0.3 - 2 : -iw + 0.3, 52 - 6, split - 3]) cube([2, 12, 3 + eps]);
    translate([s > 0 ? iw - 0.3 - 2 : -iw + 0.3, -52 - 6, split - 3]) cube([2, 12, 3 + eps]);
    translate([45 - 6, s > 0 ? id - 0.3 - 2 : -id + 0.3, split - 3]) cube([12, 2, 3 + eps]);
    translate([-45 - 6, s > 0 ? id - 0.3 - 2 : -id + 0.3, split - 3]) cube([12, 2, 3 + eps]);
  }
}
module baffle() {
  difference() {
    union() {
      baffle_solid(fun_t);
      translate([0, 0, split]) linear_extrude(bfl_t) outline();
      clip_keepers();
      baffle_tabs();
      plate_clip_keepers();
    }
    translate([0, 0, throat_z - 1]) linear_extrude(sleeve_top - throat_z + 1.3) throat2d(0);
    hull() {
      translate([0, 0, sleeve_top - 0.05]) linear_extrude(0.01) throat2d(-0.2);
      translate([0, 0, split]) linear_extrude(eps) mouth2d(0);
      translate([0, 0, split + bfl_t + 1]) linear_extrude(eps) mouth2d(0);
    }
    // reliefs round the four plate posts (post tops 35.5, r 4; plate can rise ~0.5)
    for (x = [-1, 1], y = [-1, 1]) translate([x * (84 / sqrt(2) / 2 + 2.5 / sqrt(2)), y * (84 / sqrt(2) / 2 + 2.5 / sqrt(2)), throat_z - 1]) cylinder(r = 5.5, h = 36.4 - throat_z + 1);
    // notches the crown clips pass through
    // inner edge 56.8 (was 57.4): the 2.4 mm flat-catch tooth bends the clip ~1.5 mm in at this
    // height while the crown goes on (astra + fable review, 2026-12-13)
    mirror_x() for (y = cc_y) hull() {
      translate([56.8, y - cc_hw - 0.6, split + 0.5]) cube([W / 2 - 56.8 + 1, 2 * cc_hw + 1.2, bfl_t - 1]);
      translate([56.8, y - cc_hw - 1.4, split - eps]) cube([W / 2 - 56.8 + 1, 2 * cc_hw + 2.8, eps]);
      translate([56.8, y - cc_hw - 1.4, split + bfl_t]) cube([W / 2 - 56.8 + 1, 2 * cc_hw + 2.8, eps]);
    }  // ~16 mm2 open beside each clip: tape over later
    for (c = crown_pins) translate([c[0], c[1], split - 1]) cylinder(d = 4.0, h = bfl_t + 2);   // crown pin holes
    // harness pass, back-left: seal with hot glue after the wires are in
    translate([-40, 56, split - eps]) cube([36, 6, bfl_t + 2 * eps]);
  }
}

// ================= crown =================
module grille_cuts() {
  for (x = [-iw + 12 : slot_pitch : iw - 12]) for (s = [-1, 1])
    translate([x - slot_w / 2, s > 0 ? id - eps : -D / 2 - eps, slot_z0]) cube([slot_w, wall + 2 * eps, slot_h]);
  for (y = [-id + 12 : slot_pitch : id - 12]) if (abs(abs(y) - 35) > 9) for (s = [-1, 1])
    translate([s > 0 ? iw - eps : -W / 2 - eps, y - slot_w / 2, slot_z0]) cube([wall + 2 * eps, slot_w, slot_h]);
}
// two-colour crown (Kyle, 2026-12-14): the thin slats between two neighbouring grille slots print
// white (nozzle 1), everything else black. Wider solid bits between slot groups stay black.
module slat_boxes() {
  xs = [for (x = [-iw + 12 : slot_pitch : iw - 12]) x];
  ys = [for (y = [-id + 12 : slot_pitch : id - 12]) if (abs(abs(y) - 35) > 9) y];
  for (i = [0 : len(xs) - 2]) if (abs(xs[i + 1] - xs[i] - slot_pitch) < 0.01) for (s = [-1, 1])
    translate([xs[i] + slot_w / 2, s > 0 ? id - 0.01 : -D / 2 - 0.01, slot_z0]) cube([slot_pitch - slot_w, wall + 0.02, slot_h]);
  for (i = [0 : len(ys) - 2]) if (abs(ys[i + 1] - ys[i] - slot_pitch) < 0.01) for (s = [-1, 1])
    translate([s > 0 ? iw - 0.01 : -W / 2 - 0.01, ys[i] + slot_w / 2, slot_z0]) cube([wall + 0.02, slot_pitch - slot_w, slot_h]);
}
cwin_z = [72.5, 77.0];
crown_pins = [[-52, -58], [52, -58], [-52, 58], [52, 58]];   // locate the crown on the baffle (+-0.2)             // crown windows the clip tops snap into
module crown() {
  difference() {
    union() {
      difference() {
        translate([0, 0, crown_z]) linear_extrude(deck_top - crown_z) outline();
        translate([0, 0, crown_z - eps]) linear_extrude(deck_top - deck_t - crown_z + eps) outline(wall);
      }
      for (g = guides) translate([g[0], g[1], deck_top - guide_depth]) cylinder(d = g[2] + 4, h = guide_depth);
      // corner columns carrying the locating pins (deck to crown bottom, so they print deck-down)
      for (c = crown_pins) translate([c[0], c[1], crown_z]) {
        cylinder(d = 8, h = deck_top - crown_z);
        translate([0, 0, -2]) cylinder(d1 = 3.2, d2 = 3.6, h = 2 + eps);
      }
      // header holder block under the deck
      translate([-hdr_len / 2 - 2, hdr_y - 3.4, hdr_face - 8.5 - hdr_floor]) cube([hdr_slot + 3.8, 6.8, deck_top - (hdr_face - 8.5 - hdr_floor)]);
    }
    grille_cuts();
    for (g = guides) translate([g[0], g[1], deck_top - guide_depth + 1.2]) cylinder(d = g[2], h = guide_depth);   // 1.2 floor
    // header: drops in from the top onto a 0.4 floor (plugging in pushes it onto the floor); the
    // legs come out 2+ mm below for soldering. hdr_cap, glued on the deck over the header's edges,
    // takes the pull when the stage above comes off. The stage above needs a 1.5 mm relief for it.
    translate([-hdr_len / 2 - 0.05, hdr_y - 1.375, hdr_face - 8.5]) cube([hdr_slot, 2.75, 8.5 + 2]);   // left wall puts pin 1 at its nominal x
    translate([-hdr_len / 2 + 0.3, hdr_y - 0.8, hdr_face - 8.5 - 1]) cube([hdr_len - 0.6, 1.6, 2]);   // leg slot
    // extra sound exits in the deck corners, outside the stage above's ~80 mm footprint
    for (sx = [-1, 1], sy = [-1, 1]) for (k = [0 : 3])
      translate([sx * 40, sy * 47, deck_top - deck_t - 1]) rotate(sx * sy * 45) translate([-9 + 0, -6.75 + k * 4.5 - 1.5, 0]) cube([18 - abs(k - 1.5) * 4, 3, deck_t + 2]);
    // crown windows the clip tops snap into
    mirror_x() for (y = cc_y) translate([iw - eps, y - cc_hw - 1.6, cwin_z[0]]) cube([wall + 2 * eps, 2 * cc_hw + 3.2, cwin_z[1] - cwin_z[0]]);
    for (l = latch_slots) translate([l[0] - 1.7, l[1] - 6, deck_top - deck_t - 1]) cube([3.4, 12, deck_t + 2]);
  }
}

// ================= clips (modelled on the +x side, in place) =================
module plate_clip() {   // tooth: flat underside on the ledge, ramp on top so the plate pushes it out;
                        // top hook hangs on the wall rail; install by tilting it in before the plate
  rail_top = split - 2.4;
  translate([0, -pc_y, 0]) rotate([90, 0, 0]) mirror([0, 0, 1]) linear_extrude(2 * pc_y) polygon([
    [52.9, ledge_z + 0.1], [57.1, ledge_z + 0.1], [57.1, 40 - 3.2], [57.25, 40 - 3.1], [57.25, rail_top], [60.2, rail_top],
    [60.2, split - 0.2], [55.3, split - 0.2],
    [55.3, ledge_z + 5.1], [52.9, ledge_z + 1.1]]);
}
module crown_clip(y = 35) {   // a spring between two windows: the square bottom tooth sits in the tray
                              // window; the top tooth snaps 2.4 mm into the crown window (nearly
                              // flush with the outside). 45 deg lead-in on top, flat catch underneath
                              // (Kyle, after the white fit test): the crown locks on and won't pull off.
                              // To remove it, press the four teeth in through the crown windows and
                              // lift (or the release key, build-plan section 11). 0.6 mm vertical play
                              // so the tooth still drops in if the crown sits a little high or the
                              // window's bridged bottom edge sags (fable review).
  translate([0, y - cc_hw, 0]) rotate([90, 0, 0]) mirror([0, 0, 1]) linear_extrude(2 * cc_hw) polygon([
    [58.9, cc_bot], [60.5, cc_bot],
    [60.5, win_z[0] + 0.1], [62.5, win_z[0] + 0.1], [62.5, win_z[1] - 0.1], [60.5, win_z[1] - 0.1],    // bottom tooth
    [60.5, cwin_z[0] + 0.6], [62.9, cwin_z[0] + 0.6], [60.5, cwin_z[0] + 3.0],   // top tooth: flat catch, 45 deg lead-in
    [59.6, cwin_z[1] + 0.85], [58.9, cwin_z[1] + 0.85]]);   // 45 deg top chamfer for a clip leaning outward
}

// ================= panels =================
module panel_blank(s) {
  translate([-win - 3.3 + pcl, s > 0 ? p_out - pt : -p_out, pz0]) cube([2 * (win + 3.3 - pcl), pt, split - pz0 - 0.2]);
}
module front_panel() {
  y0 = -p_out; yi = y0 + pt;      // outer and inner faces
  difference() {
    union() {
      panel_blank(-1);
      // LED tube: Kyle's calipers (2026-12-13): body 5.0, flange 5.2, base to dome tip 8.88. The
      // 5.3 bore prints ~5.0-5.1, so the flange stops on the tube's back end (fit test 2 showed
      // that). Tube 7.6 deep from the outer face (was 8.4; both reviews: 8.88 likely includes a ~1 mm
      // flange, so 8.4 left the dome ~0.5 under the face). Dome pokes out ~0.3 (1 mm flange) to ~1.3
      // (no flange in the 8.88). Not measured yet: the flange thickness. Glue from behind.
      translate([led[0], yi - eps, led[1]]) rotate([-90, 0, 0]) cylinder(d = 9.5, h = led_depth - pt + eps);
      // button: a round bore behind the face; the cap goes in from behind, then the switch, glued
      // where it just touches the cap
      translate([btn[0], yi - eps, btn[1]]) rotate([-90, 0, 0]) cylinder(d = 13, h = btn_bore);
    }
    // knob: 7.4 wide slot, +-0.5 sideways and +-0.6 up/down (8.4 x 8.6 overall). Kyle's white fit
    // test (2026-12-13): the old 9.6 x 10 hole worked but was a bit big for his 11.25 mm washer.
    // Thinned to 1.6 from
    // the INSIDE (the pot body sits in it): a recess on the outer face would face the bed.
    hull() for (dx = [-0.5, 0.5], dz = [-0.6, 0.6]) translate([knob[0] + dx, y0 - 1, knob[1] + dz]) rotate([-90, 0, 0]) cylinder(d = 7.4, h = pt + 2);
    translate([knob[0] - knob_edge - 2, y0 + 1.6, amp_pcb_z - 1.7]) cube([32, 2, knob[1] + 7 - amp_pcb_z + 1.7]);  // +-2 mm for the pot offset
    translate([led[0], y0 - 1, led[1]]) rotate([-90, 0, 0]) cylinder(d = 5.3, h = 20);
    translate([btn[0], y0 - 1, btn[1]]) rotate([-90, 0, 0]) cylinder(d = 6.0, h = pt + 2);
    translate([btn[0], yi - eps, btn[1]]) rotate([-90, 0, 0]) cylinder(d = 9.2, h = btn_bore + 1);
  }
}
// USB-C breakout (Kyle's calipers + photos, 2026-12-15): board 20.5 x 14.25 x 1.97, 2.75 mounting
// holes at the socket-side corners, 8 pads/pins (CC2 SBU1 D+ D- CC1 SBU2 VBUS GND, 2.54) along the far
// edge. Socket 9.08 wide, 7.43 deep, top 2.82 above the board, front 0.25 past the board edge.
ub = [20.5, 14.25, 1.97]; usk = [9.08, 7.43, 2.82];
usb = [-8, 18];                    // socket centre (x, z) on the back panel
ub_z = usb[1] - ub[2] - usk[2] / 2;   // board underside
// slide switch (Kyle, 2026-12-14/15): body 8.65 x 4 x 4, slider 1.45 wide, 3 out, 1.87 travel,
// 3 breadboard-pitch pins 4.5-5 long out the opposite face, no ears.
swb = [8.65, 4, 4]; sw = [14, 18];
// Kyle's idea (2026-12-15): the switch plugs into a 1x3 female header (cut from the 2.54 strip) glued
// in a sleeve behind it, and goes in from OUTSIDE, so a worn switch is swapped without opening the base.
sw_rec = 0.5;                      // body face 0.5 under the panel's outer face; slider pokes ~2.5 out
sh = [3 * 2.54, 2.54, 8.5];        // the 1x3 female header body (x, z, length along y)
sw_hole = [swb[0] + 0.7, swb[1] + 0.7];   // starts on the bed layer (elephant foot): 0.7 + a 0.4 chamfer (fable)
sw_st = 0.6;                       // header stops: 0.6 thick, so the pins go ~4 mm into the header
sh_stub = 1.6;                     // extra sleeve length for the stub left by cutting through a 4th position
module back_panel() {   // board drops into a pocket from above, socket at the window, hot-glued;
                        // switch plugs in from outside into a 1x3 female header in a sleeve behind it.
  y1 = p_out - pt; yb = p_out - sw_rec - swb[2];   // inner face; switch body's back face
  // pocket (x, y): 15.0 deep for a board 14.5 from socket front to far edge, so it drops in with the
  // socket clear of the panel, then slides forward 0.5 (socket into the window) and is glued there.
  // The far bar prints as a bridge; the spare 0.5 also covers its sag (astra round 2). Fill the
  // ~0.75 gap behind the glued board with hot glue so the bar takes the plug's push (round 3).
  pk = [ub[0] + 0.5, ub[1] + 0.25 + 0.8];
  difference() {
    union() {
      panel_blank(1);
      for (s = [-1, 1]) translate([usb[0] + s * (pk[0] / 2 + 0.75) - 0.75, y1 - pk[1] - 1.5, ub_z - 2]) {
        cube([1.5, pk[1] + 1.5 + eps, 2 + ub[2] + 1]);                                   // side wall
        translate([s > 0 ? -2.3 : 1.5, 0, 0]) cube([2.3 + eps, pk[1] + 1.5 + eps, 2]);   // floor rail
      }
      // back stop: a full-width bar behind the board (its rear corners are rounded), board height only
      translate([usb[0] - pk[0] / 2 - eps, y1 - pk[1] - 1.5, ub_z]) cube([pk[0] + 2 * eps, 1.5, ub[2] + 1]);
      // switch pocket + header sleeve behind the panel, 1.2 walls; the sleeve ends at the header's back
      translate([sw[0] - sw_hole[0] / 2 - 1.2, yb - sw_st - sh[2], sw[1] - sw_hole[1] / 2 - 1.2])
        cube([sw_hole[0] + 2.4 + sh_stub, y1 - (yb - sw_st - sh[2]) + eps, sw_hole[1] + 2.4]);
    }
    // the floor rails stop 5.5 mm short of the far edge: the pads sit ~2.7 from it (astra, photo scale)
    // (the cut includes the rail under the bar, so nothing hangs off the side walls there)
    for (s = [-1, 1]) translate([usb[0] + (s > 0 ? pk[0] / 2 - 2.4 : -pk[0] / 2), y1 - pk[1] - 1.5 - eps, ub_z - 2.1]) cube([2.4, 5.5 + 1.5, 2.1 + eps]);
    // plug overmould window: USB-C spec overmoulds are <= 12.35 x 6.5; this prints ~13.1 x 7.5
    translate([usb[0] - 6.7, y1 - 1, usb[1] - 3.9]) cube([13.4, pt + 2, 7.8]);
    // switch: a body-sized hole from outside. (A switch whose slider snaps off needs the base opened:
    // pry notches can't reach behind the body past the header stops - astra round 3.)
    translate([sw[0] - sw_hole[0] / 2, yb, sw[1] - sw_hole[1] / 2]) cube([sw_hole[0], swb[2] + sw_rec + 1, sw_hole[1]]);
    hull() {   // 0.4 chamfer at the outer face (the bed layer)
      translate([sw[0] - sw_hole[0] / 2 - 0.4, p_out - eps, sw[1] - sw_hole[1] / 2 - 0.4]) cube([sw_hole[0] + 0.8, 1, sw_hole[1] + 0.8]);
      translate([sw[0] - sw_hole[0] / 2, p_out - 0.4, sw[1] - sw_hole[1] / 2]) cube([sw_hole[0], eps, sw_hole[1]]);
    }
    // 45 deg steps from the switch seat down to the sleeve between the stops, so only the two short
    // stops print as bridges over the hole (fable: a flat ledge there sags onto the switch's seat)
    hull() {
      translate([sw[0] - 3.25, yb - eps, sw[1] - sw_hole[1] / 2]) cube([6.5, eps, sw_hole[1]]);
      translate([sw[0] - 3.25, yb - sw_st - 0.6, sw[1] - sh[1] / 2 - 0.25]) cube([6.5, eps, sh[1] + 0.5]);
    }
    // header sleeve: the header goes in from BEHIND (cut through the 4th position: room for the stub on
    // +x, factory end against the -x wall). 1 mm stops at its front ends keep it from following the
    // switch out; the printed sw_keeper, glued over the sleeve's end, takes the switch's push.
    difference() {
      translate([sw[0] - sh[0] / 2 - 0.25, yb - sw_st - sh[2] - 1, sw[1] - sh[1] / 2 - 0.25]) cube([sh[0] + 0.5 + sh_stub, sh[2] + 1 + sw_st + eps, sh[1] + 0.5]);
      // stops start 3.25 out from the centre: clear of the pins even with the header hard left
      translate([sw[0] - sh[0] / 2 - 0.5, yb - sw_st, sw[1] - 3]) cube([sh[0] / 2 - 3.25 + 0.5, sw_st + eps, 6]);
      translate([sw[0] + 3.25, yb - sw_st, sw[1] - 3]) cube([sh[0] / 2 + sh_stub, sw_st + eps, 6]);
    }
  }
}
module sw_keeper_in_place() {
  yb = p_out - sw_rec - swb[2];
  w = sw_hole[1] + 2.4 + 3.0;   // keeper height (z)
  translate([sw[0] - sw_hole[0] / 2 - 1.2 - 1.5, yb - sw_st - sh[2] - 1.2, sw[1] + w / 2]) rotate([-90, 0, 0]) sw_keeper();
}
// pushes onto the end of the switch's header sleeve and is glued there: the header can't be pushed
// back when the switch goes in. Its slot passes the header's tails (and their wires).
module sw_keeper() {
  o = [sw_hole[0] + 2.4 + sh_stub, sw_hole[1] + 2.4];   // sleeve outside (x, z)
  difference() {
    cube([o[0] + 0.6 + 2.4, o[1] + 0.6 + 2.4, 1.2 + 3]);
    translate([1.2, 1.2, 1.2]) cube([o[0] + 0.6, o[1] + 0.6, 3 + eps]);
    // U slot, 3.5 tall, open to one edge: slides on sideways over soldered tails (fable)
    translate([1.5 + sw_hole[0] / 2 + 1.2 - 3.6, -eps, -eps]) cube([7.2, (o[1] + 3.0) / 2 + 1.75, 1.2 + 2 * eps]);
  }
}
module btn_backer() {   // pushes into the bore behind the switch; its 4 legs pass through the holes
  difference() {
    cylinder(d = 9.0, h = 1.6);
    for (x = [-3.25, 3.25], y = [-2.25, 2.25]) translate([x, y, -1]) cylinder(d = 1.4, h = 4);
  }
}
// amp shelf: an L glued to the panel's inner face under the PCB once the nut is tight (Kyle's
// "shelf/slot for it to settle into"); the fork arms carry the board's two side edges
module amp_shelf() {
  difference() {
    union() { cube([32, 2, 8]); translate([0, 0, 6]) cube([32, 18, 2]); }
    translate([4, 4, 5]) cube([24, 20, 4]);    // open middle: solder joints and parts clear
  }
}
module shelf_in_place() { translate([knob[0] - knob_edge - 2, -p_out + pt, amp_pcb_z - 8]) amp_shelf(); }
module backer_in_place() { translate([btn[0], -p_out + pt + 1.0 + 0.6 + 3.2, btn[1]]) rotate([-90, 0, 0]) btn_backer(); }
module cap() { cylinder(d = 8.6, h = 1.0); cylinder(d = 5.4, h = 1.0 + pt + 1.8); }   // flange inside, 1.8 proud

// ================= stand-ins (pictures only) =================
module plate_standin() { color("WhiteSmoke") translate([0, 0, zp]) import("stl/speaker-base.stl"); }
module speaker_standin() {
  color("DimGray") translate([0, 0, flange_top - 1]) linear_extrude(1) difference() { frame2d(0); circle(d = 70); }
  color("#111") translate([0, 0, flange_top]) linear_extrude(1) difference() { circle(d = 75.5); circle(d = 66); }   // the ring Kyle measured
  color("Silver") translate([0, 0, flange_top - 25]) { cylinder(d = 32, h = 8); translate([0, 0, 8]) cylinder(d1 = 34, d2 = 76, h = 16); }
  color("#151515") translate([0, 0, flange_top - 9]) cylinder(d1 = 26, d2 = 69, h = 8.6);
  color("Goldenrod") translate([-24, -3, flange_top - 21]) cube([3, 6, 2]);  // solder tabs, low on the basket
}
module amp_standin() {
  bx = knob[0] - knob_edge;
  color("Green") translate([bx, -p_out + 1.6, amp_pcb_z]) cube([28, 20, 1.6]);
  color("Teal") translate([knob[0] - 5.3, -p_out + 1.6, amp_pcb_z + 1.6]) cube([10.6, 9, 11]);
  color("Silver") translate([knob[0], -p_out - 15, knob[1]]) rotate([-90, 0, 0]) cylinder(d = 7, h = 17.4);
  color("#333") translate([knob[0], -p_out - 14, knob[1]]) rotate([-90, 0, 0]) knob_part();
  color("Black") translate([bx + 10, -p_out + pt + 8, amp_pcb_z + 1.6]) cube([7, 5, 2]);
}
module button_standin() { color("#555") translate([btn[0] - 3, -p_out + pt + 1.0 + 0.6, btn[1] - 3]) cube([6, 3.2, 6]); }
module led_standin() { color("Red", 0.7) translate([led[0], -p_out + led_depth - 8.88, led[1]]) rotate([-90, 0, 0]) { translate([0, 0, 2.5]) sphere(d = 4.9); translate([0, 0, 2.5]) cylinder(d = 4.9, h = 8.88 - 2.5); translate([0, 0, 8.88]) cylinder(d = 5.2, h = 1); } }   // flange on the tube end
module header_standin() { color("Black") translate([-hdr_len / 2, hdr_y - 1.25, hdr_face - 8.5]) cube([hdr_len, 2.5, 8.5]); }
// harness plug on the perfboard: 1x14 male with pin 4 clipped off; the cable's 1x14 female has hole 4
// plugged with a bit of plastic. An off-centre key blocks reversed AND shifted fits (a key at the end
// would let a reversed plug slide one pitch over). Reversed would put servo 5 V on the audio lines.
// Harness disconnect: plug_dock is hot-glued on the baffle flange top at the back (position not critical).
// Glue the male header into the dock too; unplug by the female's exposed 3 mm, not the wires; give the
// board-side wires ~120 mm so the baffle lifts 30 mm and sets aside. It sits under the crown and holds a 1x14 male header lying flat, pins pointing inward (-y); pin 4 is clipped
// off as the key and the cable's 1x14 female has hole 4 plugged. The dock's end walls only let the
// female go on dead-centre, so it can't go on reversed or shifted. Board side: wires from the
// perfboard come up through the baffle pass and solder to the male's tails. Crown side: the header
// wires end in the female, with a slack loop in the crown cavity. Crown up 13 mm, unplug, done.
// Positions 1-3 = header pins 1-3, position 4 = key, positions 5-14 = header pins 4-13.
dock_x0 = 3; dock_y = 58;           // male body: x dock_x0..+35.56, y dock_y..+2.5, on the flange
module plug_dock() {
  L = 14 * 2.54;
  difference() {
    union() {
      translate([dock_x0 - 1.6, dock_y - 11.5, crown_z]) cube([L + 3.2, 15, 1.2]);                    // base
      translate([dock_x0 - 1.6, dock_y + 2.5 + 0.15, crown_z]) cube([L + 3.2, 1.2, 1.2 + 2.6]);       // back wall
      for (x = [dock_x0 - 1.6, dock_x0 + L + 0.4]) translate([x, dock_y - 11.5, crown_z]) cube([1.2, 15, 1.2 + 3.6]);  // end walls
    }
    translate([dock_x0 + 0.4, dock_y + 2.5, crown_z + 1.2]) cube([L - 0.8, 3, 10]);   // tails' wires out the back (wall only at the ends)
  }
}
module dock_male() { color("Black") translate([dock_x0, dock_y, crown_z + 1.2]) cube([14 * 2.54, 2.5, 2.5]); }
module dock_female() { color("#202020") translate([dock_x0 + 0.1, dock_y - 6 - 8.5, crown_z + 1.2]) cube([14 * 2.54 - 0.2, 8.5, 2.5]); }
// cap over the crown header: glued to the deck top; its 1.6 slot clears the socket row while its
// edges hold the header's shoulders down
module hdr_cap() {
  difference() {
    translate([-hdr_len / 2 - 3, hdr_y - 3.4, deck_top]) cube([hdr_len + 6, 6.8, 1.2]);
    translate([-hdr_len / 2 + 0.3, hdr_y - 0.8, deck_top - 1]) cube([hdr_len - 0.6, 1.6, 4]);
  }
}
// volume knob for the pot's bare knurled 6 mm shaft (press fit; the coupon has a test ring)
knob_bore = 6.0;
module knob_part() {
  difference() {
    union() {
      cylinder(d = 16, h = 11);
      for (a = [30 : 30 : 330]) rotate(a) translate([8, 0, 0]) cylinder(d = 1.6, h = 11, $fn = 12);
      translate([7, -1, 0]) cube([3, 2, 11]);   // pointer fin
    }
    translate([0, 0, 2]) cylinder(d = knob_bore, h = 10);
  }
}
module card_standin() { color("Peru") translate([-58.4, card_y - card_len / 2, floor_t]) cube([1.6, card_len, card_h]); }
module usb_standin() {
  y1 = p_out - pt;
  color("#1d4f9c") translate([usb[0] - ub[0] / 2, y1 - ub[1], ub_z]) cube(ub);
  color("Silver") translate([usb[0] - usk[0] / 2, y1 + 0.25 - usk[1], ub_z + ub[2]]) cube(usk);
}
module switch_standin() {
  y1 = p_out - pt; yf = p_out - sw_rec;   // body front face
  color("Silver") translate([sw[0] - swb[0] / 2, yf - swb[2], sw[1] - swb[1] / 2]) cube(swb);
  color("#222") translate([sw[0] - 0.725 - 0.9, yf - eps, sw[1] - 0.75]) cube([1.45, 3, 1.5]);   // slider (on position)
  color("Gold") for (dx = [-2.54, 0, 2.54]) translate([sw[0] + dx - 0.25, yf - swb[2] - 4.8, sw[1] - 0.25]) cube([0.5, 4.8, 0.5]);
  // 1x3 female header behind it (front sw_st behind the switch body: the stops), tails out the back
  color("#111") translate([sw[0] - sh[0] / 2, yf - swb[2] - sw_st - sh[2], sw[1] - sh[1] / 2]) cube([sh[0], sh[2], sh[1]]);
  color("Gold") for (dx = [-2.54, 0, 2.54]) translate([sw[0] + dx - 0.32, yf - swb[2] - sw_st - sh[2] - 3, sw[1] - 0.32]) cube([0.64, 3, 0.64]);
}
wire_only = "";   // set to a colour to export just those wires (for the 3D viewer)
module wire(pts, c, d = 1.6) { if (wire_only == "" || wire_only == c) color(c) for (i = [0 : len(pts) - 2]) hull() { translate(pts[i]) sphere(d = d, $fn = 8); translate(pts[i + 1]) sphere(d = d, $fn = 8); } }
// header pins (viewed from above, controls nearest you, pin 1 on the left):
// 1 GP6 audio PWM, 2 audio return, 3 GP11 PTT, 4 GP7 LED, 5 GP8 beeper,
// 6-7 head GND, 8-9 head +5 V, 10-11 servo GND, 12-13 servo +5 V
hdr_colors = ["Yellow", "#222", "Lime", "Blue", "Orange", "#222", "#222", "Red", "Red", "#222", "#222", "Red", "Red"];
module wires() {
  pin_y = -p_out + pt + 18.5; pz = amp_pcb_z + 2.5;
  bx = knob[0] - knob_edge;   // amp pins from the left: R, G, L | +, - | L-, L+, R+, R-
  pin = function(i) bx + [1.5, 4, 6.5, 11.5, 14, 18.5, 21, 23.5, 26][i];
  lane = -51;         // wires run along x = -51: inside the plate clip, outside the speaker basket
  // speaker tabs -> amp L+ / L- (twisted pair, never to ground)
  wire([[-22.5, -1, flange_top - 20], [-40, -1, 17], [lane, -20, 18], [lane, -41, 19], [pin(6), -43, 19], [pin(6), pin_y, pz]], "Red");
  wire([[-22.5, 1, flange_top - 20], [-40, 1, 16], [lane + 1, -20, 17], [lane + 1, -42, 18], [pin(5), -43.5, 18], [pin(5), pin_y, pz]], "#222");
  // amp G, L (input from the divider), +, - (power) -> perfboard
  for (k = [1, 2, 3, 4]) wire([[pin(k), pin_y, pz], [pin(k), -43 + k * 0.3, 16 + k], [lane - 1 - k * 0.6, -40, 14 + k], [lane - 1 - k * 0.6, 18, 13 + k], [-56.6, 20 + 3 * k, 13 + k]],
    ["", "#222", "Yellow", "Red", "#222"][k], 1.1);
  // LED and button -> perfboard (behind the amp, then the same lane)
  wire([[led[0], -p_out + 12, led[1]], [led[0], -42, 32], [lane + 3.5, -42, 26], [lane + 3.5, 20, 20], [-56.6, 36, 19]], "Blue", 1.1);
  // returns (grounds) for the LED and the button
  wire([[led[0] + 1.3, -p_out + 12, led[1]], [led[0] + 1.3, -43, 31], [lane + 3, -43, 25], [lane + 3, 20, 19], [-56.6, 34, 17]], "#222", 1.1);
  wire([[btn[0] + 2, -p_out + pt + 8, btn[1] - 2], [btn[0] + 5, -43, 28], [lane + 2.5, -42, 24], [lane + 2.5, 19, 18], [-56.6, 33, 16]], "#222", 1.1);
  wire([[btn[0], -p_out + pt + 8, btn[1]], [btn[0] + 4, -42, 30], [lane + 4, -41, 25], [lane + 4, 21, 21], [-56.6, 38, 18]], "Lime", 1.1);
  // USB-C (back) -> switch -> perfboard 5 V bus
  wire([[usb[0] + 6.35, p_out - pt - ub[1] + 2.7, ub_z + ub[2] + 0.5], [usb[0] + 6.35, 47, 22], [16.54, 47, 22], [16.54, p_out - sw_rec - swb[2] - sw_st - sh[2] - 2.5, sw[1]]], "Red", 1.4);   // VBUS -> switch
  // the back panel lifts 57 mm to come out: these leads get a ~90 mm slack loop
  wire([[14, p_out - sw_rec - swb[2] - sw_st - sh[2] - 2.5, sw[1]], [14, 47, 15], [20, 53, 30], [5, 54, 44], [-20, 53, 30], [lane, 42, 13], [-56.6, 40, 12]], "Red", 1.4);         // switch -> bus
  wire([[usb[0] + 8.89, p_out - pt - ub[1] + 2.7, ub_z + ub[2] + 0.5], [usb[0] + 8.89, 46, 24], [18, 51.5, 28], [3, 52.5, 42], [-22, 51.5, 28], [lane + 1, 41, 11], [-56.6, 39, 10]], "#222", 1.4);
  // harness, board side: perfboard -> back-left corner -> baffle pass (sealed) -> dock male's tails
  for (i = [0 : hdr_n - 1]) let(kp = i < 3 ? i : i + 1, tx = dock_x0 + 1.27 + kp * 2.54)
    wire([[-56.6, card_y - 12 + i * 1.6, card_h + floor_t], [-50 + (i % 3) * 1.0, card_y - 12 + i * 1.6, 32.5], [-54.5 + (i % 3) * 1.0, 43 + i * 0.8, 33], [-54.5 + (i % 3) * 1.0, 45 + i * 0.7, 54], [-44 + i * 0.7, 55.5, 60],
          [-36 + i * 2.4, 59, split + 1], [-36 + i * 2.4, 62.5 + (i % 2) * 0.9, crown_z + 2.5], [tx, 62.5 + (i % 2) * 0.9, crown_z + 2.5], [tx, dock_y + 2.6, crown_z + 2.45]],
      hdr_colors[i], 0.9);
  // crown side: header legs -> slack loop in the crown cavity -> dock female
  for (i = [0 : hdr_n - 1]) let(x = -hdr_len / 2 + 1.27 + 2.54 * i, kp = i < 3 ? i : i + 1, fx = dock_x0 + 1.27 + kp * 2.54)
    wire([[x, hdr_y, hdr_face - 8.5 - 3.6], [x, 41 + (i % 3), 69], [x * 0.6 - 10, 44 + (i % 3), 74], [fx - 2, 40 + (i % 2), 70], [fx, dock_y - 6 - 8.5 - 2, crown_z + 2.5], [fx, dock_y - 6 - 8.5, crown_z + 2.45]],
      hdr_colors[i], 0.9);
}

module assembly(ex = 0) {
  color("#262626") tray();
  plate_standin(); speaker_standin(); card_standin();
  color("#3a3a3a") { mirror_x() plate_clip(); }
  translate([0, -ex, 0]) { color("#303030") front_panel(); amp_standin(); button_standin(); led_standin(); color("#3a3a3a") { shelf_in_place(); backer_in_place(); } color("#444") translate([btn[0], -p_out + pt + 1.0, btn[1]]) rotate([90, 0, 0]) cap(); }
  translate([0, ex, 0]) { color("#303030") back_panel(); usb_standin(); switch_standin(); color("#3a3a3a") sw_keeper_in_place(); }
  translate([0, 0, ex]) { color("#1c1c1c", 0.9) baffle(); color("#3a3a3a") plug_dock(); dock_male(); dock_female(); }
  translate([0, 0, 2 * ex]) { color("#262626") crown(); header_standin(); color("#3a3a3a") hdr_cap(); }
  color("#3a3a3a") mirror_x() for (y = cc_y) crown_clip(y);
  if (ex == 0) wires();
}

// ---------- print orientations ----------
module on_side_y(hw) { rotate([90, 0, 0]) translate([0, hw, 0]) children(); }   // profile flat on the bed

if (part == "assembly") assembly(explode);
else if (part == "exploded") assembly(45);
else if (part == "wires_view") { color("#262626", 0.35) tray(); plate_standin(); speaker_standin(); card_standin(); usb_standin(); color("#3a3a3a") mirror_x() plate_clip(); color("#303030") front_panel(); amp_standin(); button_standin(); led_standin(); color("#303030") back_panel(); header_standin(); wires(); }
else if (part == "section") difference() { assembly(0); translate([-10, -200, -20]) cube([300, 400, 200]); }
else if (part == "tray") tray();
else if (part == "baffle_print") translate([0, 0, split + bfl_t]) rotate([180, 0, 0]) baffle();
else if (part == "baffle") baffle();
else if (part == "crown_print") translate([0, 0, deck_top]) rotate([180, 0, 0]) crown();
else if (part == "crown_print_black") translate([0, 0, deck_top]) rotate([180, 0, 0]) difference() { crown(); slat_boxes(); }
else if (part == "crown_print_slats") translate([0, 0, deck_top]) rotate([180, 0, 0]) intersection() { crown(); slat_boxes(); }
else if (part == "crown") crown();
else if (part == "front_print") rotate([90, 0, 0]) translate([0, p_out, 0]) front_panel();
else if (part == "back_print") rotate([-90, 0, 0]) translate([0, -p_out, 0]) back_panel();
else if (part == "plate_clip_print") translate([0, 0, pc_y]) rotate([-90, 0, 0]) plate_clip();
else if (part == "crown_clip_print") translate([0, 0, cc_hw]) rotate([-90, 0, 0]) translate([0, -35, 0]) crown_clip(35);
else if (part == "cap") cap();
else if (part == "btn_backer") btn_backer();
else if (part == "plug_dock") plug_dock();
else if (part == "plug_dock_print") translate([0, 0, -crown_z]) plug_dock();
else if (part == "hdr_cap") hdr_cap();
else if (part == "sw_keeper_print") sw_keeper();
else if (part == "hdr_cap_print") translate([0, -hdr_y, -deck_top]) hdr_cap();
else if (part == "knob_print") knob_part();
else if (part == "dockm") dock_male();
else if (part == "dockf") dock_female();
else if (part == "usb") usb_standin();
else if (part == "amp_shelf") amp_shelf();
else if (part == "shelf") shelf_in_place();
else if (part == "backer") backer_in_place();
else if (part == "amp_shelf_print") translate([0, 0, 8]) rotate([180, 0, 0]) amp_shelf();
// in-place parts for collision checks
else if (part == "front") front_panel();
else if (part == "back") back_panel();
else if (part == "pclip") mirror_x() plate_clip();
else if (part == "cclip") mirror_x() for (y = cc_y) crown_clip(y);
else if (part == "amp") amp_standin();
else if (part == "speaker") speaker_standin();
else if (part == "plate") translate([0, 0, zp]) import("stl/speaker-base.stl");
else if (part == "header") header_standin();
else if (part == "card") card_standin();

else if (part == "ledb") led_standin();
else if (part == "btnsw") button_standin();
else if (part == "capin") translate([btn[0], -p_out + pt + 1.0, btn[1]]) rotate([90, 0, 0]) cap();
else if (part == "wires") wires();
