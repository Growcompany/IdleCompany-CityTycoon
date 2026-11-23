const { test } = require('node:test');
const assert = require('node:assert');
const { makeRng } = require('../sim/rng.js');
const { simulateDevelopment, gradeOf, disciplineTargets } = require('../sim/project.js');
const { fakeValues } = require('./helpers/fake_values.js');

// gate_passrate.js 의 makeEmployee 그대로 이식 — Common 신입 = 주직능 65%, 나머지 균등 분배.
function seedPts(primaryIdx) {
  const pts = new Array(6).fill(0);
  const total = 20, primary = Math.round(total * 0.65);
  pts[primaryIdx] = primary;
  let rem = total - primary;
  for (let k = 0; rem > 0; k++, rem--) pts[k % 6] += 1;
  return pts;
}

test('게이트 통과율: 4인 무탭 >= 0.90, 3인 무탭 0.60~0.85 (gate_passrate 기준선)', () => {
  const V = fakeValues();
  const roster3 = [0, 1, 2].map(i => ({ level: 1, star: 0, disciplinePts: seedPts(i) }));
  const roster4 = [0, 1, 2, 3].map(i => ({ level: 1, star: 0, disciplinePts: seedPts(i) }));
  const row = V.dt('DT_Project_Game')[0];
  // N=2000(시드 0~1999)은 4인 결과가 90.15%로 점근율(~91.3~91.6%, N=50000 확인)에서 벗어난 통계적 불운 구간이라
  // 90% 하한과 마진이 0.15pp뿐이었음(리뷰 지적) — N을 8000으로 올려 표본추정치를 점근율 근처에 앉힌다.
  const N = 8000;
  const rate = roster => {
    let pass = 0;
    for (let s = 0; s < N; s++) if (simulateDevelopment(makeRng(s), V, {}, roster, row, { tapDuty: 0 }).passGate) pass++;
    return pass / N;
  };
  const r4 = rate(roster4);
  assert.ok(r4 >= 0.90, `4인 통과율 ${r4}`);
  const r3 = rate(roster3);
  assert.ok(r3 >= 0.60 && r3 <= 0.85, `3인 통과율 ${r3}`);
});

test('gradeOf 경계: 1.625=S, 1.25=A, 0.875=B, 0.5=C', () => {
  const V = fakeValues();
  assert.strictEqual(gradeOf(1.625, V), 'S');
  assert.strictEqual(gradeOf(1.25, V), 'A');
  assert.strictEqual(gradeOf(0.875, V), 'B');
  assert.strictEqual(gradeOf(0.5, V), 'C');
});

test('disciplineTargets: weight>0 슬롯만 양수, 합이 ΣTarget 119.2 상당', () => {
  const V = fakeValues();
  const row = V.dt('DT_Project_Game')[0];
  const targets = disciplineTargets(V, row);
  assert.strictEqual(targets.length, 6);
  assert.strictEqual(targets[4], 0); // Weight_Server=0
  const sum = targets.reduce((a, b) => a + b, 0);
  assert.ok(Math.abs(sum - 119.2) < 1, `ΣTarget ${sum}`);
  // Weight_Dev(4)가 최댓값 → TargetBase 그 자체를 받음
  assert.ok(targets[1] > targets[0] && targets[1] > targets[2]);
});

test('simulateDevelopment: stepScores 길이=6, q/grade 정합', () => {
  const V = fakeValues();
  const row = V.dt('DT_Project_Game')[0];
  const roster = [0, 1, 2, 3].map(i => ({ level: 1, star: 0, disciplinePts: seedPts(i) }));
  const r = simulateDevelopment(makeRng(1), V, {}, roster, row, { tapDuty: 0 });
  assert.strictEqual(r.stepScores.length, 6);
  assert.strictEqual(r.grade, gradeOf(r.q, V));
  assert.ok(typeof r.passGate === 'boolean');
});

test('q 최종 클램프: 극단적 저DPS도 q 하한 0.5 (StageProgressData.h:226-227 경제 절연 불변)', () => {
  const V = fakeValues();
  const row = V.dt('DT_Project_Game')[0];
  const roster = [0, 1, 2, 3].map(i => ({ level: 1, star: 0, disciplinePts: seedPts(i) }));
  const r = simulateDevelopment(makeRng(1), V, { devScorePerEmpPerSec: 0.01 }, roster, row, { tapDuty: 0 });
  assert.strictEqual(r.q, 0.5); // 스텝별 캡(2.0)만으론 안 막힘 — 가중평균 자체의 하한 클램프가 필요했던 사례
  assert.strictEqual(r.grade, 'C');
});

test('calib.devScorePerEmpPerSec / calib.noTapDuty 오버라이드가 결과에 반영된다', () => {
  const V = fakeValues();
  const row = V.dt('DT_Project_Game')[0];
  const roster = [0, 1, 2, 3].map(i => ({ level: 1, star: 0, disciplinePts: seedPts(i) }));
  const lowDps = simulateDevelopment(makeRng(1), V, { devScorePerEmpPerSec: 0.01 }, roster, row, { tapDuty: 0 });
  assert.strictEqual(lowDps.passGate, false); // DPS 를 극단적으로 낮추면 게이트를 못 넘겨야 함
  const highDuty = simulateDevelopment(makeRng(1), V, { noTapDuty: 5 }, roster, row, { tapDuty: 0 });
  assert.strictEqual(highDuty.passGate, true); // duty 를 극단적으로 높이면 게이트를 넘겨야 함
});
