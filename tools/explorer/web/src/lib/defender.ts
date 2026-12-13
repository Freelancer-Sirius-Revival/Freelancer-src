// Ship-local metres, rounded to millimetres. Each fixed part's Cmpnd/Cons/Fix
// transform is applied to Hardpoints/.../Position in li_elite.cmp.
// Item names come from the guide's li_elite_save.fl. The hull is a schematic.
export type Vec = [number, number, number];
export interface Point {
  name: string;
  part: string;
  position: Vec;
  item?: string;
}

export const groups: Record<string, Point[]> = {
  'Equipment': [
    { name: 'HpWeapon03', part: 'Li_star_wing_lod1', position: [5.052, -1.799, 4.963], item: 'li_gun01_mark04' },
    { name: 'HpWeapon04', part: 'Li_port_wing_lod1', position: [-5.008, -1.794, 4.986], item: 'li_gun01_mark04' },
    { name: 'HpWeapon01', part: 'Root', position: [0.932, -0.426, -3.351], item: 'li_gun01_mark03' },
    { name: 'HpWeapon02', part: 'Root', position: [-0.926, -0.437, -3.351], item: 'li_gun01_mark04' },
    { name: 'HpWeapon05', part: 'Root', position: [0, 1.43, -3.377] },
    { name: 'HpTurret01', part: 'Li_Spoiler_lod1', position: [0.005, 2.298, 7.361], item: 'li_turret02_mark01' },
    { name: 'HpTorpedo01', part: 'Root', position: [0, -1.117, -4.163] },
    { name: 'HpCM01', part: 'Li_Spoiler_lod1', position: [2.773, 1.444, 7.332], item: 'ge_s_cm_01' },
    { name: 'HpMine01', part: 'Li_Spoiler_lod1', position: [-2.769, 1.443, 7.331] },
    { name: 'HpShield01', part: 'Root', position: [0.005, 2.309, 4.692], item: 'npc_shield01_mark03' },
    { name: 'HpMount', part: 'Root', position: [0, -4.561, 1.712] },
    { name: 'HpThruster01', part: 'Li_Engine02_lod1', position: [0.001, -2.365, 6.742], item: 'ge_s_thruster_01' },
  ],
  'Effects': [
    { name: 'HpEngine01', part: 'Li_Engine01_lod1', position: [0, 0.315, 8.15] },
    { name: 'HpEngine02', part: 'Li_Engine02_lod1', position: [0.001, -1.626, 7.224] },
    { name: 'HpEngineGlow', part: 'Li_Engine01_lod1', position: [0, -0.81, 11.179] },
    { name: 'HpContrail01', part: 'Li_star_wing_lod1', position: [6.963, -3.351, 2.248], item: 'contrail01' },
    { name: 'HpContrail02', part: 'Li_port_wing_lod1', position: [-6.88, -3.351, 2.248], item: 'contrail01' },
    { name: 'HpTractor_Source', part: 'Root', position: [0, -0.475, -6.546] },
  ],
  'Lights': [
    { name: 'HpHeadlight', part: 'Root', position: [0, -0.475, -6.546], item: 'LargeWhiteSpecial' },
    { name: 'HpRunningLight01', part: 'Root', position: [0.768, 1.751, -2.091], item: 'SlowSmallBlue' },
    { name: 'HpRunningLight02', part: 'Root', position: [-0.772, 1.751, -2.091], item: 'SlowSmallBlue' },
    { name: 'HpRunningLight03', part: 'Li_Spoiler_lod1', position: [-1.89, 2.258, 8.408], item: 'SlowSmallBlue' },
    { name: 'HpRunningLight04', part: 'Li_Spoiler_lod1', position: [1.916, 2.258, 8.408], item: 'SlowSmallBlue' },
    { name: 'HpDocklight01', part: 'Li_star_wing_lod1', position: [6.963, -3.351, -0.673], item: 'DockingLightRedSmall' },
    { name: 'HpDocklight02', part: 'Li_port_wing_lod1', position: [-6.88, -3.351, -0.673], item: 'DockingLightRedSmall' },
  ],
  'Damage caps': [
    { name: 'DpPortwing', part: 'Root', position: [-2.525, -1.376, 3.566] },
    { name: 'DpStarboardwing', part: 'Root', position: [2.53, -1.376, 3.566] },
    { name: 'DpSpoiler', part: 'Root', position: [0.001, 1.892, 7.307] },
    { name: 'DpEngine01', part: 'Root', position: [0.001, 0.284, 7.739] },
    { name: 'DpEngine02', part: 'Root', position: [0.001, -1.626, 6.164] },
  ],
  'Hull': [
    { name: 'HpCockpit', part: 'Root', position: [0, 0, -5.5] },
    { name: 'HpPilot', part: 'Root', position: [0, -0.225, -4.155] },
    { name: 'HpBayDoor01', part: 'Root', position: [0.006, 1.741, 1.863] },
    { name: 'HpBayDoor02', part: 'Root', position: [0.006, 3.322, 1.863] },
    { name: 'HpCloak01', part: 'Root', position: [0.042, 0, 1.308] },
    { name: 'HpRadar01', part: 'Root', position: [0, 1.28, -0.59] },
  ],
};

const cockpit = groups.Hull[0];
export const cameras: Point[] = [
  { ...cockpit, item: 'Cockpit camera' },
  { name: 'Chase camera', part: 'HpCockpit + camera_offset', position: [0, 8, cockpit.position[2] + 34] },
  { name: 'HpCockpitEx', part: 'Root', position: [0, 7, 34.5], item: 'Unused by the chase camera' },
];

export interface Face { corners: Vec[]; fill: string }
const faces: Face[] = [];

// Join octagonal cross sections along the ship's longitudinal axis.
type Section = [z: number, y: number, halfWidth: number, halfHeight: number];
function body(sections: Section[], palette: string[]) {
  const rings = sections.map(([z, y, w, h]) =>
    [[-.55, 1], [.55, 1], [1, .46], [1, -.58], [.52, -1], [-.52, -1], [-1, -.58], [-1, .46]]
      .map(([u, v]): Vec => [u * w, y + v * h, z]));
  faces.push({ corners: rings[0], fill: palette[2] });
  rings.slice(1).forEach((ring, j) => {
    const prev = rings[j];
    ring.forEach((v, i) => {
      const n = (i + 1) % ring.length;
      faces.push({ corners: [v, ring[n], prev[n], prev[i]], fill: palette[Math.min(i, 8 - i)] });
    });
  });
  faces.push({ corners: rings[rings.length - 1], fill: palette[4] });
}

const alloy = ['#7b9cb9', '#577c9f', '#3b5b7e', '#243e60', '#1b304a'];
const dark = ['#506a88', '#385372', '#284565', '#19304c', '#101f35'];
body([[-6.55,-.4,.28,.22], [-4.3,-.25,.98,.69], [-2.4,0,1.43,1.31],
  [-1,0,1.72,1.65], [2,0,1.95,1.8], [5.4,.2,1.58,1.67], [7,.35,1.16,1.08]], alloy);
body([[-6,-.12,.32,.18], [-4.5,.48,.75,.49], [-3,.86,.89,.53], [-2.5,.82,.83,.4]],
  ['#7fdaef', '#4b9ebf', '#28587b', '#143958', '#112944']);
body([[4.6,.36,1.23,1.14], [7.6,.32,.98,.98], [8.14,.32,.69,.69]], dark);
body([[3.5,-1.15,.84,.59], [6.15,-1.6,.81,.76], [7.2,-1.63,.49,.5]], dark);

for (const side of [-1, 1]) {
  const at = (x: number, y: number, z: number): Vec => [side * x, y, z];
  const root = at(1.4, -.35, -.25);
  const tip = at(6.93, -3.35, -.68);
  const edge = at(6.93, -3.35, 2.25);
  const aft = at(1.28, -.59, 6.45);
  const ridge = at(4.95, -1.78, 4.97);
  const mid = at(4.5, -1.34, 1.94);
  const fin = at(3.43, 1.57, 7.34);
  faces.push(
    { corners: [root, tip, mid], fill: '#577c99' },
    { corners: [mid, tip, edge], fill: '#3c6083' },
    { corners: [mid, edge, ridge], fill: '#294561' },
    { corners: [mid, ridge, aft, root], fill: '#476788' },
    { corners: [root, mid, at(2.1, -.43, 4.8)], fill: '#375675' },
    { corners: [at(0, 1.8, 5.2), fin, at(2, 2.23, 8.44), at(0, 2.31, 8.43)], fill: '#7593af' },
    { corners: [at(0, 1.4, 7.1), fin, at(2, 2.23, 8.44), at(0, 2.31, 8.43)], fill: '#3c5a79' },
  );
}

export const hull = faces;
