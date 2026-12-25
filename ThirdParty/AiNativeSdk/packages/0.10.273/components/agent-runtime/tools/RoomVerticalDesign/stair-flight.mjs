// Publisher-internal preparation for the multi-storey authoring contract.
// No new SDK operation/schema; lowers dimensions into existing native relations.
// A connector is not an enclosed map or permission to run an Actor.
const EPS = 1e-7;
function requireValue(ok, code) { if (!ok) throw Error(code); }
function bounded(n, low, high) { return Number.isFinite(n) && n >= low && n <= high; }
function fields(v, keys, code) {
  requireValue(v && typeof v === 'object' && !Array.isArray(v) && Object.keys(v).every(k => keys.includes(k)), code);
}
export const STAIR_DESIGN_POLICY = Object.freeze({
  preferredRiserMeters: .2, minimumTreadMeters: .3, maximumPitchDegrees: 35,
  headroomMarginMeters: .15, slabThicknessMeters: .4,
  guardHeightMeters: 1.2, guardThicknessMeters: .18, maximumSteps: 36
});

export function sizeStraightFlight(request, calibration) {
  fields(request, ['riseMeters', 'runMeters', 'clearWidthMeters', 'landingDepthMeters'], 'stair_request_field_unsupported');
  const {riseMeters: rise, runMeters: run, clearWidthMeters: width, landingDepthMeters: landing} = request;
  requireValue(bounded(rise, .4, 7) && bounded(run, .6, 30) && bounded(width, .1, 8) && bounded(landing, .1, 8), 'stair_dimensions_invalid');
  const p = calibration?.player, camera = calibration?.camera;
  requireValue(calibration?.coordinateSystem?.worldUnitsPerMeter === 1 && p && camera &&
    bounded(p.capsuleRadiusMeters, .05, 2) && bounded(p.capsuleHeightMeters, .2, 6) &&
    p.capsuleHeightMeters > 2 * p.capsuleRadiusMeters && bounded(p.skinWidthMeters, .001, .2) &&
    bounded(p.stepHeightMeters, .01, 1) && bounded(p.maximumWalkableSlopeDegrees, 1, 80) &&
    bounded(camera.collisionRadiusMeters, 0, 2), 'stair_calibration_required');
  const policy = STAIR_DESIGN_POLICY;
  const standingDiameter = 2 * (p.capsuleRadiusMeters + p.skinWidthMeters);
  const circulationWidth = Math.max(1, standingDiameter + 2 * camera.collisionRadiusMeters);
  requireValue(width + EPS >= circulationWidth, 'stair_width_below_circulation_budget');
  requireValue(landing + EPS >= Math.max(width, circulationWidth), 'stair_landing_too_short');
  // Reserve skin instead of using the absolute physics limit as an ordinary step.
  const riserLimit = Math.min(policy.preferredRiserMeters, p.stepHeightMeters - p.skinWidthMeters);
  requireValue(riserLimit > 0, 'stair_step_budget_empty');
  const stepCount = Math.ceil(rise / riserLimit - EPS), riser = rise / stepCount, tread = run / stepCount;
  requireValue(stepCount <= policy.maximumSteps, 'stair_step_budget_exceeded');
  requireValue(tread + EPS >= policy.minimumTreadMeters, 'stair_run_too_short');
  const pitch = Math.atan2(rise, run) * 180 / Math.PI;
  requireValue(pitch <= Math.min(policy.maximumPitchDegrees, p.maximumWalkableSlopeDegrees) + EPS, 'stair_pitch_exceeded');
  const requiredHeadroom = p.capsuleHeightMeters + 2 * p.skinWidthMeters + policy.headroomMarginMeters;
  // Upper floor underside is rise - slabThickness, relative to the lower floor top.
  // Enlarge the void back toward the approach by capsule radius+skin. This is
  // a required reservation, NOT an assertion that a real slab has been cut.
  const firstIntrudingStep = Array.from({length: stepCount}, (_, i) => i + 1)
    .find(i => rise - policy.slabThicknessMeters - i * riser < requiredHeadroom - EPS);
  const openingStart = Math.max(-landing, (firstIntrudingStep - 1) * tread - p.capsuleRadiusMeters - p.skinWidthMeters);
  return {
    ...request, stepCount, riserMeters: riser, treadMeters: tread, pitchDegrees: pitch,
    standingDiameterMeters: standingDiameter, minimumCirculationWidthMeters: circulationWidth,
    requiredHeadroomMeters: requiredHeadroom,
    requiredUpperSlabOpening: {fromAlongFlightMeters: openingStart, toAlongFlightMeters: run,
      clearWidthMeters: width, reason: 'swept_player_head_envelope', applied: false},
    policy: {...policy}, runtimeVerified: false, actorPlaytestAuthorized: false
  };
}

export function compileStraightFlight(request, calibration) {
  const sizing = sizeStraightFlight(request, calibration);
  const {stepCount, riserMeters: riser, treadMeters: tread, clearWidthMeters: width, landingDepthMeters: landing} = sizing;
  const policy = sizing.policy, thickness = policy.slabThicknessMeters;
  const part = (partId, relation, size, extra = {}) => ({partId, relation, size,
    semanticRole: 'vertical_circulation_support', colorRole: 'walkable_floor',
    collisionPolicy: 'solid', traversalRole: 'support', ...extra});
  const parts = [part('stair-lower-landing', 'seed', [width, thickness, landing])];
  const chain = ['stair-lower-landing'];
  for (let i = 1; i <= stepCount; i++) {
    const id = `stair-tread-${i}`;
    parts.push(part(id, 'attach_positive_z', [width, thickness, tread], {anchorPartId: chain.at(-1), offset: [0, riser, 0]}));
    chain.push(id);
  }
  parts.push(part('stair-upper-landing', 'attach_positive_z', [width, thickness, landing], {anchorPartId: chain.at(-1)}));
  chain.push('stair-upper-landing');
  // Solid side parapets are structural guards, not decorative rods. Both end
  // ports remain explicit open connections; they require a map attachment.
  for (const support of [...parts]) for (const side of ['negative_x', 'positive_x']) {
    parts.push(part(`${support.partId}-guard-${side}`, `attach_${side}`,
      [policy.guardThicknessMeters, policy.guardHeightMeters, support.size[2]], {
        anchorPartId: support.partId, offset: [0, (thickness + policy.guardHeightMeters) / 2, 0],
        semanticRole: 'vertical_circulation_guard', colorRole: 'structural_wall', traversalRole: 'obstacle'
      }));
  }
  const spatialContracts = chain.slice(1).map((id, i) => ({contractId: `stair-seam-${i}`, relation: 'walkable_connected',
    fromPartId: chain[i], toPartId: id, maxGap: 0, maxHeightDelta: riser,
    minLateralOverlap: sizing.minimumCirculationWidthMeters}));
  return {sizing, plan: {schema: 'ai.native.construction_plan.v1', planId: 'straight-stair-preparation',
    planKind: 'level_blockout', themeId: 'theme.masonry_fortified.v0.1', origin: [0, thickness / 2, 0],
    boundaryMode: 'open', parts, spatialContracts, topologyContracts: [{contractId: 'stair-support-chain',
      relation: 'walkable_surface_set_connected', partIds: chain, maxGap: 0, maxHeightDelta: riser,
      minLateralOverlap: sizing.minimumCirculationWidthMeters}]},
    status: 'connector_preparation_not_a_map', runtimeVerified: false, actorPlaytestAuthorized: false};
}

// Independently measure native output, including candidate overhead obstacles.
// Geometry only: no collider, head/camera sweep, side-escape or L1 claim.
export function reviewFlightGeometry(compiled, geometry, calibration) {
  const request = Object.fromEntries(['riseMeters', 'runMeters', 'clearWidthMeters', 'landingDepthMeters'].map(k => [k, compiled.sizing[k]]));
  const sizing = sizeStraightFlight(request, calibration), findings = [];
  const check = (ok, code, partId) => { if (!ok) findings.push({code, partId}); };
  const result = () => ({status: findings.length ? 'failed' : 'static_connector_dimensions_verified', findings,
    runtimeVerified: false, actorPlaytestAuthorized: false, floorOpeningVerified: false, wholeMapVerified: false});
  if (geometry?.valid !== true || !Array.isArray(geometry.parts)) {
    findings.push({code: 'native_geometry_required'}); return result();
  }
  const byId = new Map(), tolerance = .0002;
  const near = (a, b) => Math.abs(a - b) <= tolerance;
  for (const p of geometry.parts) {
    if (byId.has(p.partId)) findings.push({code: 'duplicate_part', partId: p.partId});
    if (!Array.isArray(p.position) || p.position.length !== 3 || !p.position.every(Number.isFinite) ||
        !Array.isArray(p.size) || p.size.length !== 3 || !p.size.every(n => Number.isFinite(n) && n > 0) ||
        !Array.isArray(p.rotationEulerRadians) || p.rotationEulerRadians.length !== 3 ||
        !p.rotationEulerRadians.every(n => Number.isFinite(n) && near(n, 0))) {
      findings.push({code: 'axis_aligned_geometry_required', partId: p.partId}); continue;
    }
    byId.set(p.partId, p);
  }
  const chain = ['stair-lower-landing', ...Array.from({length: sizing.stepCount}, (_, i) => `stair-tread-${i + 1}`), 'stair-upper-landing'];
  const lower = byId.get(chain[0]);
  if (!lower) { findings.push({code: 'lower_landing_missing'}); return result(); }
  const top = p => p.position[1] + p.size[1] / 2;
  const bound = (p, axis, sign) => p.position[axis] + sign * p.size[axis] / 2;
  const lowerTop = top(lower), start = bound(lower, 2, 1), supports = new Set(chain);
  const guards = new Set(chain.flatMap(id => ['negative_x', 'positive_x'].map(side => `${id}-guard-${side}`)));
  for (let i = 0; i < chain.length; i++) {
    const id = chain[i], p = byId.get(id);
    if (!p) { findings.push({code: 'support_missing', partId: id}); continue; }
    const landing = i === 0 || i === chain.length - 1;
    const expectedTop = lowerTop + (i === 0 ? 0 : Math.min(i, sizing.stepCount) * sizing.riserMeters);
    const expectedZ = i === 0 ? lower.position[2] : i === chain.length - 1 ?
      start + sizing.runMeters + sizing.landingDepthMeters / 2 : start + (i - .5) * sizing.treadMeters;
    check(near(top(p), expectedTop) && near(p.position[0], lower.position[0]) && near(p.position[2], expectedZ), 'support_alignment_mismatch', id);
    check(near(p.size[0], sizing.clearWidthMeters) && near(p.size[1], sizing.policy.slabThicknessMeters) &&
      near(p.size[2], landing ? sizing.landingDepthMeters : sizing.treadMeters), 'support_size_mismatch', id);
    const previous = i ? byId.get(chain[i - 1]) : null;
    if (previous) {
      check(near(bound(previous, 2, 1), bound(p, 2, -1)), 'support_seam_gap_or_overlap', id);
      check(Math.abs(top(p) - top(previous)) <= calibration.player.stepHeightMeters - calibration.player.skinWidthMeters + tolerance,
        'support_rise_above_calibration', id);
    }
    for (const [side, sign] of [['negative_x', -1], ['positive_x', 1]]) {
      const guardId = `${id}-guard-${side}`, g = byId.get(guardId);
      if (!g) { findings.push({code: 'guard_missing', partId: guardId}); continue; }
      check(near(bound(g, 0, -sign), bound(p, 0, sign)) && bound(g, 1, -1) <= top(p) + tolerance &&
        bound(g, 1, 1) >= top(p) + sizing.policy.guardHeightMeters - tolerance &&
        bound(g, 2, -1) <= bound(p, 2, -1) + tolerance && bound(g, 2, 1) >= bound(p, 2, 1) - tolerance,
        'guard_coverage_mismatch', guardId);
    }
    const half = sizing.standingDiameterMeters / 2;
    const envelope = {lo: [p.position[0] - half, top(p) + calibration.player.skinWidthMeters, bound(p, 2, -1) - half],
      hi: [p.position[0] + half, top(p) + sizing.requiredHeadroomMeters, bound(p, 2, 1) + half]};
    for (const obstacle of byId.values()) {
      if (supports.has(obstacle.partId) || guards.has(obstacle.partId)) continue;
      const hit = [0, 1, 2].every(axis => Math.min(envelope.hi[axis], bound(obstacle, axis, 1)) -
        Math.max(envelope.lo[axis], bound(obstacle, axis, -1)) > tolerance);
      if (hit) findings.push({code: 'headroom_obstructed', partId: id, obstaclePartId: obstacle.partId});
    }
  }
  return result();
}
