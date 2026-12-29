// Writes highsaber.txt: a small human with closed hands, and how HighSaber's replay viewer has it hold sabers. physics_test.cpp has to come to the same.
// node test/highsaber.mjs path/to/high-saber > test/highsaber.txt
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const from = name => import(pathToFileURL(resolve(process.argv[2], 'server/HighSaber.Server/wwwroot/hyperviewer', name + '.js'))), { Body } = await from('body'), { rotate, spin } = await from('math');
const places = { root: [null, 0, 0, 0], hips: ['root', 0, .95, 0], spine: ['hips', 0, .12, 0], chest: ['spine', 0, .15, 0], neck: ['chest', 0, .22, 0], head: ['neck', 0, .1, .01] };
for (const [side, x] of [['left', -1], ['right', 1]]) Object.assign(places, {
  [side + 'Shoulder']: ['chest', .04 * x, .17, 0], [side + 'UpperArm']: [side + 'Shoulder', .12 * x, 0, 0], [side + 'LowerArm']: [side + 'UpperArm', .24 * x, 0, 0], [side + 'Hand']: [side + 'LowerArm', .22 * x, 0, 0],
  [side + 'Index']: [side + 'Hand', .08 * x, 0, .03], [side + 'Little']: [side + 'Hand', .07 * x, 0, -.03],
  [side + 'UpperLeg']: ['hips', .09 * x, -.05, 0], [side + 'LowerLeg']: [side + 'UpperLeg', 0, -.42, .01], [side + 'Foot']: [side + 'LowerLeg', 0, -.4, -.01],
});
const names = Object.keys(places), nodes = names.map((name, i) => ({ name, parent: names.indexOf(places[name][0]), position: places[name].slice(1), rotation: /Hand|UpperArm/.test(name) ? [0, Math.sin(.2 * (i % 3)), 0, Math.cos(.2 * (i % 3))] : [0, 0, 0, 1], scale: [1, 1, 1] }));
// Where the bones are stays as written above, however the ones above them are turned
const turnOf = i => i < 0 ? [0, 0, 0, 1] : spin(turnOf(nodes[i].parent), nodes[i].rotation), back = ([x, y, z, w]) => [-x, -y, -z, w];
nodes.forEach(n => { n.position = rotate(back(turnOf(n.parent)), n.position); });
const bones = Object.fromEntries(names.flatMap((n, i) => /root|Index|Little/.test(n) ? [] : [[n, i]]));
const rest = new Body({ nodes, bones }).rest, meshes = ['left', 'right'].map((side, k) => {
  const hand = bones[side + 'Hand'], { p, r } = rest[hand], x = k ? 1 : -1, points = [];
  for (let z = 0; z < 6; z++) for (let a = 0; a < 16; a++) points.push([x * (.055 + Math.cos(a / 8 * Math.PI) * .03), -.028 + Math.sin(a / 8 * Math.PI) * .028, -.04 + z * .016]);
  for (let i = 0; i < 8; i++) for (let z = 0; z < 6; z++) points.push([x * i * .012, 0, -.04 + z * .016]);
  // The mesh is in the avatar's space, so the hand's bind takes it into the hand
  const q = back(r), column = v => [...rotate(q, v), 0], bind = Float32Array.from([...column([1, 0, 0]), ...column([0, 1, 0]), ...column([0, 0, 1]), ...rotate(q, p.map(v => -v)), 1]);
  return { points: Float32Array.from(points.flatMap(v => v.map((n, i) => n + p[i]))), indices: new Uint32Array(0), skin: { bones: [hand], binds: [bind], joints: new Uint16Array(points.length * 4), weights: Float32Array.from({ length: points.length * 4 }, (_, i) => +!(i % 4)) } };
});
const body = new Body({ nodes, bones, meshes, knuckles: Object.fromEntries(['left', 'right'].map(s => [s, [names.indexOf(s + 'Index'), names.indexOf(s + 'Little')]])) });
const line = (...all) => console.log(all.flat(9).map(v => typeof v === 'number' ? +v.toFixed(6) : v).join(' '));
nodes.forEach(n => line('node', n.name, n.parent, n.position, n.rotation));
meshes.forEach(({ points, skin }) => { line('mesh', skin.bones[0], [0, 1, 2].map(r => [0, 1, 2, 3].map(c => skin.binds[0][c * 4 + r]))); for (let i = 0; i < points.length; i += 3) line('point', [...points.subarray(i, i + 3)]); });
for (const side of ['left', 'right']) line('grip', body.grips[side].position, body.grips[side].rotation, body.lengths[side].arm);
line('eyes', body.eyes);
const unit = q => { const l = Math.hypot(...q); return q.map(v => v / l); };
let seed = 7; const chance = () => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 1073741824 - 1; };
for (let n = 0; n < 20; n++) {
  const pose = { head: { position: [0, 1.62, 0], rotation: [0, 0, 0, 1] } };
  for (const [side, x] of [['left', -1], ['right', 1]]) pose[side] = { position: [x * (.25 + .25 * chance()), 1.1 + .4 * chance(), .4 + .3 * chance()], rotation: unit([chance() * .8 - .2, chance() * .7, chance() * .9, 1]) };
  body.walk(() => pose, 2);
  body.pose(1, pose);
  const world = i => { const { parent } = nodes[i]; if (parent < 0) return { p: body.p[i], r: body.r[i] }; const w = world(parent); return { p: rotate(w.r, body.p[i]).map((v, k) => v + w.p[k]), r: spin(w.r, body.r[i]) }; };
  const out = one => [one.p.map(v => v * body.scale), one.r], made = ['left', 'right'].map(side => ['UpperArm', 'LowerArm', 'Hand'].map(b => out(world(bones[side + b]))));
  for (const side of ['left', 'right']) body.r[bones[side + 'Shoulder']] = nodes[bones[side + 'Shoulder']].rotation;
  ['left', 'right'].forEach((side, k) => { const chest = body.motion.at(1).chest; line('pose', k, pose[side].position, pose[side].rotation, out(world(bones[side + 'Shoulder'])), out(world(bones[side + 'UpperArm']))[0], chest, body.scale, body.lengths[side].arm[0] / Math.hypot(...places[side + 'LowerArm'].slice(1)), made[k]); });
}
