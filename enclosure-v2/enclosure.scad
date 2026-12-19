// MLX90642BCB handheld V2 • mm • plastic thread-forming pan heads 2.5 x 6 (11), 2 x 6 (2, plus 2 for vertical clip)
// +Z faces the scene, +Y is up, +X is the USB side (left when viewing the LCD).
// Individual print parts are placed on the bed. Assembly uses installed coordinates.
/* [Output] */
part = "assembly"; // [assembly, exploded, probe_exploded, chassis, head, grip, optic, retainer, clearance, fit]

/* [ES3C28P / ES3N28P display reference] */
touch_display = true; // reference only, the same four pillars fit both boards

/* [Battery switch - re-export chassis after changing this] */
switch_type = "SS12F15VG6"; // [SS12F15VG6,1101M1S3ZQE2]

/* [Exterior lettering] */
engrave_labels = true;

/* [Protected one-cell pack, including its sealed edges and protection board] */
pack_length = 75;
pack_width = 22;
pack_thickness = 8;

/* [16 x 11 mm MLX90642BCB carrier PCB] */
landscape_probe = false; // false: parts/optic.stl with vertical slot. true: optional/optic-landscape.stl
sensor_board_width = 11;
sensor_board_length = 16;
sensor_board_thickness = 1.6;
// From PCB centre to lens centre in installed XY. Horizontal pads shown at -X.
lens_offset = [0,0];
// Melexis Fig.35: package 11.87 +/-0.30 high. Default allows 0.63 stand-off.
// Measure from the populated PCB surface to the front rim of the barrel.
lens_height = 12.5;
optic_throat = 14;
solder_tail = 3.0; // max projection from PCB rear, including solder

/* [Future camera cable] */
slit_length = 26;
slit_height = 3.8;

/* [Hidden] */
$fn = 64;
e = 0.04;
engrave_depth = 0.60;
seam = 14;
back = 28;
split_y = -41;
pcb_seat = 6.70;
pcb_thickness = 1.60;
pcb_skin = 1.00;
display_stack = touch_display ? 4.30 : 2.80;
glass_land = pcb_seat-4.30-0.45;
screen_xy = [-3.08,0.10];
lens_xy = [-9,7.5];
plate_base = 26.2;
plate_top = 32.2;
plate_screw_x = 17.5;
lens_tip = plate_top-0.6;
module_seat = lens_tip-lens_height;
module_xy = lens_xy-lens_offset;
// Horizontal seat. All dimensions are in the seated PCB's coordinate frame.
tray_size = [sensor_board_length+0.70,sensor_board_width+0.70];
tray_lip = min(1.2,sensor_board_thickness-0.25);
tray_back = module_seat-tray_lip;
tray_bore = 11.4;
tray_relief = 2.8;
tray_land_x = sensor_board_length/2-3.0;
tray_flare = module_seat+tray_relief+0.40;
axial_play = 0.20; // hard stop; add soft pads only after measuring the actual board
pad_depth = 0.30;
keeper_stop = module_seat-sensor_board_thickness-axial_play;
keeper_thick = 2;
// Both pan-head sizes use the same length, measured under the head.
screw_len = 6;
// Nominal ODs, not metric machine threads. Tune pilots to the actual fastener and process.
head_d = 4.0;
head_h = 1.60;
pilot_d = 1.65;
pass_d = 2.40;
head_clear_d = head_d+0.50;
large_pilot_d = 2.05;
large_pass_d = 2.90;
large_clear_d = 5.55;
post_d = 5.40;
post_top = 19.2; // keep the 2.5 mm screw head below the curved lower shoulders
lid_seat = post_top+2.20;
keeper_recess = 0.90;
keeper_recess_d = head_clear_d;
keeper_head_h = head_h;
component_z = pcb_seat+pcb_thickness+4.70;
keeper_gap = keeper_stop-keeper_thick-component_z;
keeper_screw_gap = keeper_gap+keeper_recess-keeper_head_h;
tail_gap = (landscape_probe ? module_seat-sensor_board_thickness : keeper_stop)-solder_tail-component_z;
pcb_tip_gap = pcb_seat-pcb_skin-(screw_len-pcb_thickness);
optic_pilot_end = 20.15;
optic_boss_end = optic_pilot_end-1.05;
ear_pitch = sensor_board_width+9;
cell_y = -90;
cell_floor = 2.6;
bay_w = pack_width+3;
bay_l = pack_length+4;
bay_h = pack_thickness+3;
head_fix = [[-36.8,29.9],[36.8,29.9],[-34.5,-29.6],[34.5,-29.6]];
grip_fix = [[-14,-46.2],[14,-46.2],[0,-135.1]];
case_fix = concat(head_fix,grip_fix);
board_fix = [for(x=[-39,39], y=[-21,21]) [x,y]];
switch_xy = [0,-33.7];
ss_switch = switch_type=="SS12F15VG6";
switch_pitch = ss_switch ? 15.0 : 17.53; // SS ear holes are visual only
switch_pin_d = 1.90;
switch_guide_gap = ss_switch ? 6.20 : 7.20;
switch_floor = 2.4;
switch_seat = switch_floor + (ss_switch ? 0.60 : 0);
ss_span = 19.60;
ss_width = 5.50;
ss_end_gap = ss_span+0.70;
switch_stroke = ss_switch ? 3.20 : 2.41;
switch_stem = ss_switch ? 3.00 : 3.86;
switch_handle = ss_switch ? 6.00 : 5.08;
switch_window = ss_switch ? [7.60,4.40] : [7.40,4.65];
switch_mark = 10.6;
card_x = -7.97;
card_z = pcb_seat+2.75;
usb_z = pcb_seat+3.40;
card_w = 15.7;
port_gap = 5.0; // clear material between the two openings, edge to edge
cable_x = card_x+card_w/2+port_gap+slit_length/2;

assert(ss_switch || switch_type=="1101M1S3ZQE2", "Unknown battery switch.");
assert(!ss_switch || (switch_window.x >= switch_stem+switch_stroke+(ss_end_gap-ss_span)+0.50 &&
       switch_window.y >= switch_stem+(switch_guide_gap-ss_width)+0.50 &&
       switch_handle-switch_seat>=2), "Check switch stroke, side play and handle projection.");
assert(pack_length>25 && pack_length<=77 && pack_width>=12 && pack_width<=23
       && pack_thickness>=4 && pack_thickness<=10,
       "This grip accepts parameter ranges L 25..77, W 12..23, T 4..10 mm.");
assert(lens_height>=11.5 && lens_height<=14, "Check stack clearance for a different lens height.");
assert(optic_throat>=12 && optic_throat<=15, "Check lens clearance and carrier strength.");
assert(slit_length>=16 && slit_length<=33 && slit_height>=3 && slit_height<=6,
       "Cable opening would exceed the reserved roof bay.");
assert(sensor_board_width>=10.8 && sensor_board_width<=11.4 && sensor_board_length>=15.6 &&
       sensor_board_length<=16.4 && sensor_board_thickness>=0.8 && sensor_board_thickness<=1.8,
       "Check keeper, snap-free edge lands, and service opening for other PCB formats.");
assert(norm(lens_offset)<=1.2, "Recheck the lens recess with a larger lens offset.");
assert(solder_tail>=0 && tail_gap>=1.0 &&
       (landscape_probe || min(keeper_gap,keeper_screw_gap)>=1.0),
       str("Less than 1 mm to display components. Keeper / screw / solder (mm): ",
           keeper_gap," / ",keeper_screw_gap," / ",tail_gap));
assert(pcb_tip_gap>=1.0 && pcb_skin>=1.0, "Check both the screw tip gap and the front skin.");
assert(plate_base-optic_pilot_end-(screw_len-(27.6-plate_base))>=0.8 &&
       optic_pilot_end-optic_boss_end>=1, "Check optic screw bottom and plastic cover.");
assert(card_z+max(3.8,slit_height)/2<=seam-1.4, "Thin roof-slot bridge.");
assert(landscape_probe ?
       (abs(lens_offset.x)+tray_size.x/2+2<=29.3/2-0.25 &&
        abs(lens_offset.y)+tray_size.y/2+2.50<=23.4/2-0.25) :
       (abs(lens_offset.x)+ear_pitch/2+3.1<=29.3/2-0.25 &&
        abs(lens_offset.y)+sensor_board_length/2+1.9<=23.4/2-0.25),
       "Probe carrier too close to the head opening.");
assert(!landscape_probe || (tray_flare+2<plate_base &&
       tray_size.y/2+2.5-abs(lens_offset.y)-optic_throat/2>=1.15 &&
       norm(lens_offset)<=0.4), "Check the landscape seat lands, ramp and wall thickness.");

// Symmetric cubic silhouette. The shoulder flows into the finger waist and the heel flares.
function cubic(a,b,c,d,t) = (1-t)*(1-t)*(1-t)*a +
    3*(1-t)*(1-t)*t*b + 3*(1-t)*t*t*c + t*t*t*d;
right_curves = [
    [[0,36.5],[14,36.5],[29,36.5],[38.5,36.5]],
    [[38.5,36.5],[46.2,36.5],[50.5,31.7],[50.5,24]],
    [[50.5,24],[50.5,13],[50.5,-10],[50.5,-19.5]],
    [[50.5,-19.5],[50.5,-28],[45.6,-31.7],[38.0,-33.3]],
    [[38.0,-33.3],[25.8,-35.9],[19.9,-43.4],[18.5,-54.0]],
    [[18.5,-54],[17.2,-64.0],[17.8,-87.4],[18.6,-102.0]],
    [[18.6,-102],[19.2,-113.0],[20.4,-122.0],[20.4,-129.0]],
    [[20.4,-129],[20.4,-137.6],[16.3,-141.5],[8.1,-141.5]],
    [[8.1,-141.5],[5.7,-141.5],[2.9,-141.5],[0,-141.5]]
];
side_pts = concat([for (c=right_curves, i=[0:9]) cubic(c[0],c[1],c[2],c[3],i/10)],[[0,-141.5]]);
edge_pts = concat(side_pts,[for (i=[len(side_pts)-2:-1:1]) [-side_pts[i].x,side_pts[i].y]]);
np = len(edge_pts);
function unit(v) = v/norm(v);
function inward(a,b) = let(v=unit(b-a)) [v.y,-v.x];
function corner_normal(i) = let(p=edge_pts[i], a=inward(edge_pts[(i+np-1)%np],p),
    b=inward(p,edge_pts[(i+1)%np])) (a+b)/(1+a*b);
normals = [for (i=[0:np-1]) corner_normal(i)];
function grip_mix(y) = let(t=max(0,min(1,(-y-27)/30))) t*t*(3-2*t);

// A course is [Z, head inset, grip inset]. All four surfaces share the same mould line.
// The profile points run clockwise from the scene side. OpenSCAD uses clockwise outer faces.
module form(courses) {
    last = len(courses)-1;
    verts = [for (s=courses,i=[0:np-1])
        let(p=edge_pts[i], q=p+normals[i]*(s[1]+(s[2]-s[1])*grip_mix(p.y))) [q.x,q.y,s[0]]];
    fs = concat([[for (i=[np-1:-1:0]) i]],
        [for (k=[0:last-1],i=[0:np-1]) each
            let(a=k*np+i,b=k*np+(i+1)%np,c=b+np,d=a+np) [[a,b,c],[a,c,d]]],
        [[for (i=[0:np-1]) last*np+i]]);
    polyhedron(verts,fs,convexity=12);
}
front_courses = [[0,3.5,5.4],[0.35,2.7,4.5],[1.2,1.55,2.8],[2.6,0.6,1.3],
                 [4.4,0.12,0.38],[6.3,0,0],[12.9,0,0],[13.45,0.15,0.15],[14,0.55,0.55]];
rear_courses = [[14,0.55,0.55],[14.55,0.15,0.15],[15.15,0,0],[17.5,0,0],
                [20.5,0.18,0.48],[23.1,0.65,1.45],[25.15,1.52,3.1],
                [26.7,2.72,5.25],[27.6,3.95,7.0],[28,4.95,8.0]];

module rr(s,r) {
    hull() for (a=[-1,1],b=[-1,1])
        translate([a*(s.x/2-r),b*(s.y/2-r)]) circle(r=r,$fn=36);
}
module panel(p,s,r,z1,z2) {
    translate([p.x,p.y,z1]) linear_extrude(z2-z1) rr(s,r);
}
module block(p,s,z1,z2) {
    translate([p.x-s.x/2,p.y-s.y/2,z1]) cube([s.x,s.y,z2-z1]);
}
module bore(p,d,z1,z2) {
    translate([p.x,p.y,z1]) cylinder(d=d,h=z2-z1);
}
// Blind pilot, with a short flared mouth for centering a plastic thread-forming screw.
// The mouth is at zEntry. dir is the direction of travel into the solid.
module pilot(p,zEntry,dir,depth,large=false) {
    d=large ? large_pilot_d : pilot_d;
    major=large ? 2.5 : 2;
    lead=major*0.25;
    translate([p.x,p.y,zEntry]) rotate([dir<0 ? 180 : 0,0,0]) {
        translate([0,0,-e]) cylinder(d=d,h=depth+e);
        translate([0,0,-e]) cylinder(d1=major*1.10,d2=d,h=lead+e);
    }
}
module flared_rect(p,wide,narrow,r,z1,z2) {
    hull() {
        panel(p,wide,r,z1,z1+e);
        panel(p,narrow,r,z2-e,z2);
    }
}
// Plumbing tools. Cross section stays in XZ for roof cuts, YZ for the USB side.
module roof_slot(x,z,s,r,y1,y2) {
    translate([x,y2,z]) rotate([90,0,0]) linear_extrude(y2-y1) rr(s,r);
}
// Only the lower corners are radiused. Both cuts continue straight through the seam.
module usb_notch(x1,x2,w,floor_z,r) {
    h=seam+r+1-floor_z;
    translate([x1,0,floor_z+h/2]) rotate([90,0,90]) linear_extrude(x2-x1) rr([w,h],r);
}
module usb_opening() {
    low=usb_z-4.75;
    usb_notch(39,53,15.6,low,2.4);
    hull() {
        usb_notch(47.5,47.55,15.6,low,2.4);
        usb_notch(50.5,53,18,low-0.8,3.2);
    }
}
// Both openings are in the white chassis and share the original microSD card plane.
module roof_openings() {
    roof_slot(card_x,card_z,[card_w,3.8],1.1,18,39);
    roof_slot(cable_x,card_z,[slit_length,slit_height],1.1,33.75,40);
    // Ease only the hidden lip where the ribbon turns into the enclosure.
    hull() {
        roof_slot(cable_x,card_z,[slit_length+.6,slit_height+.6],1.4,33.75,34.04);
        roof_slot(cable_x,card_z,[slit_length,slit_height],1.1,34.46,34.52);
    }
}
// A continuation of the right jamb hides the fixing post at oblique angles.
// Its lower edge grows from the chassis floor outside the display PCB outline.
module cable_jamb() {
    x=cable_x+slit_length/2+0.42;
    t=1.35;
    // A user-specified wider opening may consume the space reserved for the jamb.
    if (x+t+0.20 <= head_fix[1].x-7.5/2)
        translate([x,0,0]) rotate([90,0,90]) linear_extrude(t)
            offset(r=0.4) offset(delta=-0.4)
                polygon([[27.0,2.20],[35.5,2.20],[35.5,card_z+2.15],
                         [34.56,card_z+2.15],[27.5,25.05],[27.0,25.05]]);
}
// Tapered webs, 1.5 mm across. Clip their feet inside the uninterrupted outer skin.
module post_web(p,angle,reach) {
    translate([p.x,p.y,0]) rotate([0,0,angle])
        rotate([90,0,0]) linear_extrude(1.5,center=true)
            polygon([[2.8,2.1],[reach,2.1],[reach,6.0],[3.5,12.2],[2.8,12.2]]);
}
module post_webs() {
    intersection() {
        form([[1.9,2.4,3.2],[4.4,1.4,1.6],[12.5,1.4,1.4]]);
        union() {
            for (i=[0,1]) {
                post_web(head_fix[i],90,6);
                post_web(head_fix[i+2],i==1 ? -65 : -115,6.4);
                post_web(grip_fix[i],90,5.4);
                post_web(grip_fix[i],i==1 ? 0 : 180,7.5);
            }
            post_web(grip_fix[2],-90,5.7);
        }
    }
}
// Two datum faces on the non-USB end and one at the top. The other edges are free.
module board_guides() {
    for (y=[-12,12]) panel([-44.05,y],[1.6,5],0.5,2.15,pcb_seat+1.0);
    // Reach over the rebate only above the glass. The step bears on the PCB edge.
    translate([-24.5,0,0]) rotate([90,0,90]) linear_extrude(5)
        polygon([[25.65,2.15],[26.85,2.15],[26.85,pcb_seat+1.15],
                 [25.50,pcb_seat+1.15],[25.25,pcb_seat+0.90],
                 [25.25,pcb_seat+0.45],[25.65,pcb_seat+0.05]]);
}
module main_posts() {
    // Shoulders stop at the parting line. Only the slim spigots reach the lids.
    // The lip on each cap stays clear of the posts as it is lowered along Z.
    for(p=case_fix) {
        bore(p,7.50,1.65,seam);
        bore(p,post_d,seam-e,post_top-0.3);
        translate([p.x,p.y,post_top-0.3]) cylinder(h=0.3,d1=post_d,d2=post_d-0.6);
    }
}
module case_pillars(points,z1,z2,d=7.5) {
    for (p=points) bore(p,d,z1,z2);
}
module cross_rib(y,t,z1,z2,w) {
    difference() {
        block([0,y],[w,t],z1,z2);
        // Battery leads pass through this notch between the grip and the switch.
        block([0,y],[16,t+1],4.0,20);
    }
}
module battery_cradle() {
    difference() {
        panel([0,cell_y],[bay_w+3.6,bay_l+3.6],2.4,2.2,8.8);
        panel([0,cell_y],[bay_w,bay_l],0.8,cell_floor,10);
        block([0,cell_y+bay_l/2],[15,7],cell_floor,10);
        // Finger scoops aid removal of the soft pack by its pull tab.
        for (s=[-1,1]) block([s*bay_w/2,cell_y],[5,24],cell_floor+0.9,10);
    }
}
// Short stepped tongues engage the lid inside the wall. Roots grow directly out of it.
module register_tabs() {
    intersection() {
        union() {
            difference() {
                form([[12.6,1.75,1.75],[14,1.85,1.85]]);
                form([[12.5,4.05,4.05],[14.1,4.05,4.05]]);
            }
            difference() {
                form([[13.85,2.98,2.98],[15.25,3.04,3.04],[15.7,3.40,3.40]]);
                form([[13.75,4.2,4.2],[15.8,4.2,4.2]]);
            }
        }
        union() {
            for (p=[[-50,9],[50,-18],[-18,-70],[18,-70],[-19,-117],[19,-117]])
                block(p,[10,9],12,16);
        }
    }
}
// SS12F15VG6: register the ends of the stamped ears, independent of hole pitch.
// The raised seat leaves 3 mm of the 6 mm handle above the exterior face.
module switch_mount(p) {
    if (ss_switch) {
        panel(p,[ss_end_gap+3.2,switch_guide_gap+3.2],1.6,switch_floor-0.25,switch_seat);
        for (s=[-1,1])
            panel(p+[s*(ss_end_gap/2+0.70),0],[1.4,4.4],0.42,
                  switch_floor-0.2,switch_seat+1.55);
    } else {
        for (s=[-1,1]) translate([p.x+s*switch_pitch/2,p.y,switch_floor]) {
            translate([0,0,-0.25]) cylinder(h=1.45,d=switch_pin_d);
            translate([0,0,1.2]) cylinder(h=.3,d1=switch_pin_d,d2=switch_pin_d-.60);
        }
    }
    // Low side fences leave the mounting ears, lug area and centre wire passage open.
    for (s=[-1,1]) {
        q=p+[0,s*(switch_guide_gap/2+0.7)];
        panel(q,[10.0,1.4],0.5,switch_floor-0.25,switch_floor+2.9);
        hull() {
            panel(q,[10.0,1.4],0.5,switch_floor+2.85,switch_floor+2.9);
            panel(q+[0,s*0.2],[9.6,1.0],0.4,switch_floor+3.25,switch_floor+3.3);
        }
    }
}
module switch_cuts(p) {
    panel(p,[13.6,7.8],3.85,-e,0.50);
    panel(p,switch_window,0.45,-e,switch_floor+0.7);
    // Facing the screen, O is on the left and I is on the right.
    difference() {
        bore(p+[switch_mark,0],2.9,-e,0.50);
        bore(p+[switch_mark,0],1.6,-0.2,0.65);
    }
    panel(p+[-switch_mark,0],[0.72,3.0],0.35,-e,0.50);
}

// The title reads from the outside of the front shell.
module lettering(label, bounds) {
    resize(bounds)
        text(label, size=4, font="Arial:style=Bold", spacing=1.10,
             halign="center", valign="center", $fn=24);
}
module title_mark() {
    // Read from -Z. Centre on the LCD, with a slight forward slant.
    translate([screen_xy.x,28.8,-e]) linear_extrude(engrave_depth+e)
        mirror([1,0,0])
            multmatrix([[1,0.13,0,0],[0,1,0,0],[0,0,1,0],[0,0,0,1]])
                lettering("Thermal Imager",[46,5.35]);
}
module chassis() {
    board_guides();
    difference() {
        union() {
            difference() {
                form(front_courses);
                form([[2.4,3.6,4.9],[4.4,2.55,3.25],[6.4,2.45,2.5],[14.2,2.45,2.5]]);
            }
            case_pillars(board_fix,1.5,pcb_seat,5.55);
            main_posts();
            post_webs();
            switch_mount(switch_xy);
            cable_jamb();
            battery_cradle();
            cross_rib(split_y,2.5,2.15,seam,37);
            register_tabs();
        }
        // Rebate under the glass; only the four PCB lands set the stack height.
        panel([-0.18,0],[70.2,51.0],0.55,glass_land,pcb_seat+e);
        flared_rect(screen_xy,[63.6,49.2],[61.0,46.6],1.30,-e,glass_land-0.25);
        panel(screen_xy,[61.0,46.6],1.30,glass_land-0.30,2.8);
        usb_opening();
        roof_openings();
        switch_cuts(switch_xy);
        if (engrave_labels) title_mark();
        // Cut AFTER uniting the pillars and floor, so the floor cannot fill a pilot.
        for(p=board_fix) pilot(p,pcb_seat,-1,pcb_seat-pcb_skin,true);
        for(p=case_fix) pilot(p,post_top,-1,5.0,true);
    }
}
module cap_skin() {
    difference() {
        form(rear_courses);
        form([[13.9,2.52,2.55],[17.7,2.52,2.55],[20.2,2.66,3.0],
              [22.6,3.1,3.9],[24.2,3.85,5.25],[25.55,5.25,7.2]]);
    }
}
module region(is_head) {
    if (is_head) translate([-60,split_y+0.20,12]) cube([120,90,20]);
    else translate([-60,-150,12]) cube([120,150+split_y-0.20,20]);
}
module screw_wells(points) {
    for (p=points) {
        bore(p,post_d+0.8,seam-e,post_top);
        bore(p,large_pass_d,post_top-e,back+e);
        bore(p,large_clear_d,lid_seat,back+e);
    }
}
module wire_clip() {
    // Lay individual wires in from the open face. The plug never passes through a ring.
    // The two lips grow at 45 degrees in the lid's print orientation.
    difference() {
        panel([16,26.4],[10.0,4.4],1.4,19.4,26.1);
        translate([16,26.4,0]) rotate([90,0,0]) linear_extrude(7,center=true)
            polygon([[-2.05,19.0],[2.05,19.0],[1.35,19.7],[1.35,20.35],
                     [2.4,21.4],[2.4,24.0],[-2.4,24.0],[-2.4,21.4],
                     [-1.35,20.35],[-1.35,19.7]]);
    }
}
module head() {
    difference() {
        intersection() {
            form(rear_courses);
            region(true);
            union() {
                cap_skin();
                case_pillars(head_fix,post_top,back);
                cross_rib(split_y+0.2,3.0,seam,back,48);
                panel(lens_xy,[44.9,30.4],7.0,23.9,back);
                for (dx=[-plate_screw_x,plate_screw_x]) bore(lens_xy+[dx,0],6.3,optic_boss_end,back);
                wire_clip();
            }
        }
        panel(lens_xy,[42.7,27.9],6.5,plate_base,back+1);
        panel(lens_xy,[29.3,23.4],2.2,18,back+1);
        for (dx=[-plate_screw_x,plate_screw_x]) pilot(lens_xy+[dx,0],plate_base,-1,plate_base-optic_pilot_end);
        screw_wells(head_fix);
        // Through the scene-side wall, in the cooler lower shoulder opposite the optic.
        for (i=[0:2]) panel([23.8,-10-i*4.6],[21.0-i*2.5,2.15],1.07,21,back+e);
        // Axial service holes for the two top-actuated buttons on the component face.
        for (y=[-11.56,11.57]) bore([39.74,y],3.1,12.5,back+e);
    }
}
module grip() {
    difference() {
        union() {
            intersection() {
                form(rear_courses);
                region(false);
                union() {
                    cap_skin();
                    case_pillars(grip_fix,post_top,back);
                    cross_rib(split_y-0.2,3.0,seam,back,48);
                }
            }
            for (dy=[-bay_l*0.26,bay_l*0.26])
                panel([0,cell_y+dy],[bay_w-0.8,8],3.8,cell_floor+bay_h,26.4);
        }
        screw_wells(grip_fix);
        // Shallow axial flutes on the palm rest retain over 1.8 mm of skin.
        for (i=[-2:2]) panel([i*3.6,-90],[1.65,52-abs(i)*8],0.82,back-0.52,back+e);
    }
}
// Rear-loading horizontal tray. Two full-width recesses clear the four solder
// pads on either short edge. The remaining four lands set the lens depth.
// The rim stops below the PCB rear so wires can leave on either side.
module landscape_cradle() {
    difference() {
        panel(module_xy,tray_size+[4,5],2.25,tray_back,plate_base+0.18);
        panel(module_xy,tray_size,0.40,tray_back-e,module_seat);
        flared_rect(module_xy,tray_size+[0.6,0.6],tray_size,0.40,
                    tray_back-e,tray_back+0.34);
        // Cut the relief only towards the lens. Keep the lateral end stops.
        difference() {
            panel(module_xy,tray_size,0.40,module_seat-e,module_seat+tray_relief);
            block(module_xy,[2*tray_land_x,tray_size.y+2],
                  module_seat-2*e,module_seat+tray_relief+e);
        }
    }
}
// Vertical cradle. The U-keeper retains the board edge.
// Short lands at the corners and keyed walls locate the PCB; the solder-pad end is open.
module sensor_cradle() {
    difference() {
        panel(module_xy,[sensor_board_width+4.4,sensor_board_length+3.8],1.8,keeper_stop,plate_base+0.18);
        panel(module_xy,[sensor_board_width+0.55,sensor_board_length+0.6],0.22,keeper_stop-e,module_seat);
        panel(module_xy,[sensor_board_width-1.25,sensor_board_length-1.4],0.32,module_seat-e,plate_base+0.3);
        bore(lens_xy,optic_throat,keeper_stop-e,plate_base+0.30);
        block(module_xy+[0,-sensor_board_length/2],[sensor_board_width-0.9,6.0],keeper_stop-e,plate_base-0.7);
    }
    for (s=[-1,1]) bore(module_xy+[s*ear_pitch/2,0],5.4,keeper_stop,plate_base+0.18);
}
module retainer() {
    bottom=keeper_stop-keeper_thick;
    difference() {
        union() {
            panel(module_xy,[sensor_board_width+3.6,sensor_board_length+3.4],1.8,bottom,keeper_stop);
            for (s=[-1,1]) hull() {
                bore(module_xy+[s*sensor_board_width/2,0],6.2,bottom,keeper_stop);
                bore(module_xy+[s*ear_pitch/2,0],6.2,bottom,keeper_stop);
            }
        }
        // Through-opening on the solder side protects the four leads and frees the wire exit.
        block(module_xy+[0,-2.8],[sensor_board_width-1.4,sensor_board_length+2.4],bottom-e,keeper_stop+e);
        // Optional soft-pad seats on the solid crossbar, open at the inside edge.
        // Bare stop remains on both screws. Nominal PCB-to-seat gap is 0.50 mm.
        for (s=[-1,1])
            block(module_xy+[s*3.2,sensor_board_length/2-0.60],
                  [2.4,2.2],keeper_stop-pad_depth,keeper_stop+e);
        for (s=[-1,1]) bore(module_xy+[s*ear_pitch/2,0],pass_d,bottom-e,keeper_stop+e);
        for (s=[-1,1]) bore(module_xy+[s*ear_pitch/2,0],keeper_recess_d,bottom-e,bottom+keeper_recess);
    }
}
module optic() {
    difference() {
        union() {
            panel(lens_xy,[42.1,27.3],6.2,plate_base,28.10);
            flared_rect(lens_xy,[42.1,27.3],[41.7,26.3],6.2,28.04,30.15);
            flared_rect(lens_xy,[41.7,26.3],[40.9,24.5],6.2,30.08,31.7);
            flared_rect(lens_xy,[40.9,24.5],[40.2,23.8],6.2,31.64,plate_top);
            if (landscape_probe) landscape_cradle();
            else sensor_cradle();
        }
        if (landscape_probe) {
            // Build up to the seating lands gradually in the face-down print.
            bore(lens_xy,tray_bore,tray_back-e,tray_flare+e);
            translate([lens_xy.x,lens_xy.y,tray_flare])
                cylinder(h=2,d1=tray_bore,d2=optic_throat);
            bore(lens_xy,optic_throat,tray_flare+2-e,plate_top-1.96);
        } else bore(lens_xy,optic_throat,module_seat-e,plate_top-1.96);
        translate([lens_xy.x,lens_xy.y,plate_top-2])
            cylinder(h=2+e,d1=optic_throat,d2=optic_throat+4.2);
        difference() {
            bore(lens_xy,22.5,plate_top-0.38,plate_top+e);
            bore(lens_xy,20.9,plate_top-0.45,plate_top+0.1);
        }
        if (!landscape_probe)
            for (s=[-1,1]) pilot(module_xy+[s*ear_pitch/2,0],keeper_stop,1,5.7);
        for (dx=[-plate_screw_x,plate_screw_x]) {
            bore(lens_xy+[dx,0],pass_d,plate_base-e,plate_top+e);
            bore(lens_xy+[dx,0],head_clear_d,27.6,plate_top+e);
        }
    }
}
module print_back(height) { translate([0,0,height]) rotate([0,180,0]) children(); }
// Viewing aids only. The carrier outline and package envelope are nominal.
// Omit the unused, unlocated hole. Gold rings indicate the pad end and wire exit.
module probe_pcb() {
    panel(module_xy,landscape_probe ? [sensor_board_length,sensor_board_width] :
          [sensor_board_width,sensor_board_length],0.30,
          module_seat-sensor_board_thickness,module_seat);
}
module probe_pads() {
    for(i=[-1.5,-.5,.5,1.5]) {
        p=module_xy+(landscape_probe ? [-sensor_board_length/2+1.48,i*2.54] :
                                      [i*2.54,-sensor_board_length/2+1.48]);
        for(z=[module_seat-sensor_board_thickness-.07,module_seat])
            difference(){bore(p,1.78,z,z+.07);bore(p,.88,z-e,z+.07+e);}
    }
}
module probe_barrel() {
    b=lens_tip-11.87;
    difference(){
        union(){
            if(b>module_seat) bore(lens_xy,5.84,module_seat,b+.01);
            bore(lens_xy,9.14,max(b,module_seat),lens_tip-.38);
            bore(lens_xy,9.30,lens_tip-.48,lens_tip);
        }
        for (dz=[1.35,3.20]) translate([lens_xy.x,lens_xy.y,lens_tip-dz])
            rotate_extrude() translate([4.99,0]) circle(r=.75,$fn=32);
        bore(lens_xy,3.9,lens_tip-1.30,lens_tip+e);
        translate([lens_xy.x,lens_xy.y,lens_tip-.48]) cylinder(h=.48+e,d1=3.90,d2=5.25);
    }
}
module probe_window() { bore(lens_xy,3.89,lens_tip-1.30,lens_tip-1.15); }
module probe_model() {
    color("#243937") probe_pcb();
    color("#d4a557") probe_pads();
    color("#242931") probe_barrel();
    color("#577d88") probe_window();
}
// Simplified screw shank at core diameter. Thread crests are not modelled.
module probe_screw() {
    difference(){
        union(){
            cylinder(d=3.60,h=.96);
            translate([0,0,.95]) cylinder(d1=3.6,d2=2.72,h=.55);
            translate([0,0,-screw_len]) cylinder(d=1.56,h=screw_len+.02);
        }
        for(a=[0,90]) rotate([0,0,a]) translate([-1.13,-.26,.96]) cube([2.26,.52,.75]);
    }
}
module probe_fasteners(inside,spread=0) {
    for(s=[-1,1]) {
        xy=inside ? module_xy+[s*ear_pitch/2,0] : lens_xy+[s*plate_screw_x,0];
        z=inside ? keeper_stop-keeper_thick+keeper_recess-spread : 27.6+spread;
        translate([xy.x,xy.y,z]) rotate([inside ? 180 : 0,0,0]) probe_screw();
    }
}
module probe_group(gap=0,outer=true) {
    color("#bf714c") optic();
    translate([0,0,-gap]) probe_model();
    if (!landscape_probe) {
        translate([0,0,-gap*1.6]) color("#345355") retainer();
        color("#9ca6ad") probe_fasteners(true,gap*2.1);
    }
    if(outer) color("#9ca6ad") probe_fasteners(false,gap*.6);
}
// Nominal reference solids for inspection; no individual chips, plugs or wire bends.
module display_pcb() {
    difference() {
        panel([0,0],[86,50],3.5,pcb_seat,pcb_seat+pcb_thickness);
        for(p=board_fix) bore(p,3.2,pcb_seat-e,pcb_seat+pcb_thickness+e);
    }
}
module display_glass() {
    panel([-0.18,0],[69.2,50],0.25,pcb_seat-display_stack,pcb_seat);
}
module pack_model() {
    panel([0,cell_y],[pack_width,pack_length],1.2,cell_floor,cell_floor+pack_thickness);
}
// Nominal envelope from the seller's drawing. X is the direction of actuation.
// The lead holes and the mounting holes do not locate the switch in the print.
module ss_switch_model(p,travel) {
    z=switch_seat;
    difference() {
        panel(p,[ss_span,4.6],0.85,z,z+0.45);
        for (s=[-1,1]) bore(p+[s*switch_pitch/2,0],2.20,z-e,z+0.5);
    }
    panel(p,[11.5,ss_width],0.35,z,z+5.0);
    block(p+[travel*switch_stroke/2,0],[switch_stem,switch_stem],z-switch_handle,z+0.10);
    for (i=[-1:1]) translate([p.x+i*3,p.y,z]) rotate([90,0,0])
        linear_extrude(0.46,center=true) difference() {
            hull() {
                translate([0,7.0]) circle(r=0.8);
                translate([-0.8,4.85]) square([1.6,0.3]);
            }
            translate([0,6.4]) circle(d=1.0);
        }
}
module switch_model(travel=1) {
    p=switch_xy;
    if (ss_switch) ss_switch_model(p,travel);
    else ck_switch_model(p,travel);
}
module ck_switch_model(p,travel) {
    difference() {
        panel(p,[21.8,6.35],0.8,switch_floor,switch_floor+0.5);
        for(s=[-1,1]) bore(p+[s*switch_pitch/2,0],2.39,switch_floor-e,switch_floor+0.6);
    }
    block(p,[12.7,6.6],switch_floor+0.45,switch_floor+7.0);
    block(p+[travel*switch_stroke/2,0],[switch_stem,switch_stem],switch_floor-switch_handle,switch_floor+0.1);
    for(i=[-1:1]) block(p+[i*4.70,0],[0.76,2.03],switch_floor+6.9,switch_floor+11);
}
module fit_parts() {
    color("#234C47") display_pcb();
    color("#24313C") display_glass();
    color("#B2B8BC") pack_model();
    color("#343E43") switch_model();
}
module assembled(explode=0) {
    color("#d1d6cd") chassis();
    translate([0,0,explode]) color("#344f51") head();
    translate([0,-explode*0.35,explode]) color("#3f5959") grip();
    translate([0,0,explode*2.6]) probe_group(explode*.60);
}
// Side section through the clamp screws. The translucent slab is a conservative
// height envelope, not a scan of individual chips. Non-printing inspection view.
module clearance_view() {
    base=keeper_stop-keeper_thick;
    slice_center=module_xy.y;
    if (landscape_probe)
        echo("mm: horizontal PCB rear / solder tail to maximum SMD",
             module_seat-sensor_board_thickness-component_z,tail_gap);
    else echo("mm: bare keeper / pan head / solder tail to maximum SMD",
              keeper_gap,keeper_screw_gap,tail_gap);
    intersection() {
        union() {
            chassis();
            color("#344f51") head();
            color("#bf714c") optic();
            if (!landscape_probe) color("#345355") retainer();
            probe_model();
            color("#668f78") display_pcb();
            color("#24313C") display_glass();
            color([.49,.59,.56,.42]) block([0,0],[86,50],pcb_seat+pcb_thickness,component_z);
            if (!landscape_probe) for (s=[-1,1]) color("#616866") {
                p=module_xy+[s*ear_pitch/2,0];
                bore(p,head_d,base+keeper_recess-keeper_head_h,base+keeper_recess);
                bore(p,2,base+keeper_recess,base+keeper_recess+screw_len);
            }
        }
        translate([-45,slice_center-1.3,0]) cube([90,2.6,35]);
    }
}
if (part=="chassis") chassis();
else if (part=="head") print_back(back) head();
else if (part=="grip") print_back(back) grip();
else if (part=="optic") print_back(plate_top) optic();
else if (part=="retainer") print_back(keeper_stop) retainer(); // counterbores face up
else if (part=="clearance") clearance_view();
else if (part=="fit") {
    color("#d1d6cd") chassis();
    fit_parts();
    probe_group();
    color([.49,.59,.56,.30]) block([0,0],[86,50],pcb_seat+pcb_thickness,component_z);
}
else if (part=="probe_exploded") probe_group(23,false);
else if (part=="exploded") { assembled(28); fit_parts(); }
else if (part=="assembly") { assembled(); fit_parts(); }
else assert(false,"Unknown part");
