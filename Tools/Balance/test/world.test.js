const { test } = require('node:test');
const assert = require('node:assert');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { writeFixture } = require('./helpers/fake_values.js');
const { runWorld } = require('../sim/world.js');
const { makePolicy, PROFILES } = require('../sim/policy.js');
const { aggregate } = require('../sim/run.js');

// 픽스처는 프로세스당 1회만 덤프(월드 런은 파일 경로를 받는다 — loadValues 인터페이스 그대로).
const FIXTURE = path.join(os.tmpdir(), `balance_world_fixture_${process.pid}.json`);
writeFixture(FIXTURE);

const REAL_VALUES = path.join(__dirname, '..', 'out', 'values.json');

// RunResult.ledger 는 직렬화 가능한 요약(toJSON) — 인스턴스 메서드 대신 요약끼리 대조한다.
function assertLedgerConsistent(l) {
  const sums = {};
  for (const [k, v] of Object.entries(l.bySrc)) {
    const cur = k.split('|')[0];
    sums[cur] = (sums[cur] ?? 0) + v;
  }
  for (const [cur, bal] of Object.entries(l.balances)) {
    assert.ok(Math.abs((sums[cur] ?? 0) - bal) < 1e-6, `원장-잔액 불일치 ${cur}: ${sums[cur]} vs ${bal}`);
    assert.ok(bal >= -1e-9, `음수 잔액 ${cur}: ${bal}`);
  }
}

test('스모크: mid 프로필 5시드가 T3+ 도달, 원장 일관, invalid 없음', () => {
  for (let seed = 1; seed <= 5; seed++) {
    const r = runWorld({ seed, profile: 'mid', valuesPath: FIXTURE, untilTier: 3, maxCalendarDays: 30 });
    assert.strictEqual(r.invalid, undefined, `seed ${seed}: ${r.invalid}`);
    assert.ok(r.tiers.length >= 3, `seed ${seed}: T${r.tiers.length}까지만 도달`);
    assert.ok(r.endState.avgEmployeeLevel > 1, `seed ${seed}: 수동 교육 레벨업이 반영되지 않음`);
    assert.ok(r.endState.trainingXp >= 0, `seed ${seed}: 공유 교육 경험치가 음수`);
    assertLedgerConsistent(r.ledger);
  }
});
test('결정성: 같은 시드 = 같은 결과 해시', () => {
  const h = r => JSON.stringify(r.tiers) + JSON.stringify(r.ledger.balances);
  const a = runWorld({ seed: 9, profile: 'mid', valuesPath: FIXTURE, untilTier: 2 });
  const b = runWorld({ seed: 9, profile: 'mid', valuesPath: FIXTURE, untilTier: 2 });
  assert.strictEqual(h(a), h(b));
  // 다른 시드는 달라야 함(시드가 실제로 소비되는지 = 상수 시뮬레이션이 아님을 확인)
  const c = runWorld({ seed: 10, profile: 'mid', valuesPath: FIXTURE, untilTier: 2 });
  assert.notStrictEqual(h(a), h(c));
});

test('RunResult 계약: 필수 필드 + 등급 분포 + valuesHash', () => {
  const r = runWorld({ seed: 3, profile: 'mid', valuesPath: FIXTURE, untilTier: 2 });
  assert.strictEqual(r.profile, 'mid');
  assert.strictEqual(r.seed, 3);
  assert.ok(typeof r.valuesHash === 'string' && r.valuesHash.length > 0);
  for (const t of r.tiers) {
    for (const k of ['tier', 'clears', 'repeats', 'sessions', 'inAppMin', 'calendarDay']) {
      assert.ok(Number.isFinite(t[k]), `tiers[].${k} 누락/비수치`);
    }
  }
  for (const g of ['S', 'A', 'B', 'C', 'gateFail']) assert.ok(Number.isFinite(r.gradeDist[g]));
  assert.ok(Number.isFinite(r.endState.money));
});

// 목록을 PROFILES 에서 뽑는다 — 진단 arm 이 추가되면 자동으로 계약 검사에 포함된다.
test('전 프로필(진단용 midNoTap/lowTap 포함)이 정책 훅을 갖고 완주한다', () => {
  for (const profile of Object.keys(PROFILES)) {
    const p = makePolicy(profile, null);
    assert.strictEqual(p.profile, profile);
    assert.ok(p.sessionMinutes > 0 && p.sessionsPerDay > 0);
    for (const hook of ['pickProject', 'investPriority', 'useSubEconomy', 'targetGradeMix']) {
      assert.strictEqual(typeof p[hook], 'function', `${profile}.${hook} 누락`);
    }
    const mix = p.targetGradeMix();
    const sum = mix.C + mix.B + mix.A + mix.S;
    assert.ok(Math.abs(sum - 1) < 1e-9, `${profile} 등급 mix 합 ${sum}`);
    const r = runWorld({ seed: 7, profile, valuesPath: FIXTURE, untilTier: 2, maxCalendarDays: 40 });
    assert.strictEqual(r.invalid, undefined, `${profile}: ${r.invalid}`);
  }
});

test('티어 진입 규칙: 지나온 티어는 7첫클리어 + 빌딩Lv 게이트 충족', () => {
  const r = runWorld({ seed: 4, profile: 'mid', valuesPath: FIXTURE, untilTier: 3, maxCalendarDays: 40 });
  const clearToUnlock = 7;
  // 마지막(진행 중) 티어를 제외한 나머지는 전부 게이트를 넘겨서 빠져나온 것
  for (const t of r.tiers.slice(0, -1)) {
    assert.ok(t.clears >= clearToUnlock, `T${t.tier} clears=${t.clears} < ${clearToUnlock}`);
    assert.ok(t.clears <= 10, `T${t.tier} 첫클리어가 티어 프로젝트 수(10)를 초과: ${t.clears}`);
  }
  // 재개발은 첫클리어 카운트에 기여 0 (별도 집계)
  assert.ok(r.tiers.every(t => t.repeats >= 0));
  const reached = r.tiers.length;
  assert.ok(r.endState.primaryBuildingLevel >= (reached - 1) * 2,
    `빌딩 게이트 위반: Lv${r.endState.primaryBuildingLevel} < ${(reached - 1) * 2}`);
});

test('내부 어서션 실패는 throw 가 아니라 invalid 마킹 + 시드 보존', () => {
  const broken = JSON.parse(fs.readFileSync(FIXTURE, 'utf8'));
  // 운영 수익 계수를 비수치로 오염 → 첫 출시의 운영 레이트가 NaN 이 되어 내부 어서션(stableRate)이 걸려야 한다
  broken.values['op.baseRevenuePerProject'].v = 'corrupted';
  const p = path.join(os.tmpdir(), `balance_world_broken_${process.pid}.json`);
  fs.writeFileSync(p, JSON.stringify(broken));
  let r;
  assert.doesNotThrow(() => { r = runWorld({ seed: 11, profile: 'mid', valuesPath: p, untilTier: 3 }); });
  assert.ok(typeof r.invalid === 'string' && r.invalid.length > 0, 'invalid 미마킹');
  assert.strictEqual(r.seed, 11);
  fs.unlinkSync(p);
});

// 게임과 같은 무료 착수 — 시작 자금이 0 이어도 첫 세션부터 착수하고, Money 유출은 채용·강화 싱크뿐이다.
test('착수는 무료 — 시작 자금 0 에서도 착수하고 Money 유출은 K3/K4/K12 뿐', () => {
  const noReward = JSON.parse(fs.readFileSync(FIXTURE, 'utf8'));
  noReward.dt.DT_Mission = []; // 온보딩 Money·채용권 보상 0 → 시작 잔액 0
  const p = path.join(os.tmpdir(), `balance_world_free_start_${process.pid}.json`);
  fs.writeFileSync(p, JSON.stringify(noReward));
  try {
    const r = runWorld({ seed: 5, profile: 'mid', valuesPath: p, untilTier: 2, maxCalendarDays: 2 });
    assert.strictEqual(r.invalid, undefined, String(r.invalid));
    assert.strictEqual(r.ledger.bySrc['Money|S11'] ?? 0, 0, '픽스처가 시작 자금을 주고 있다');
    assert.ok(r.tiers[0].sessions >= 1 && r.endState.launches > 0, '잔액 0 에서 착수하지 못했다');
    const sinks = Object.entries(r.ledger.bySrc)
      .filter(([k, v]) => k.startsWith('Money|') && v < 0)
      .map(([k]) => k.slice('Money|'.length));
    for (const id of sinks) assert.ok(['K3', 'K4', 'K12'].includes(id), `예상 밖 Money 유출 ${id}`);
    assertLedgerConsistent(r.ledger);
  } finally {
    fs.unlinkSync(p);
  }
});

test('maxCalendarDays 를 넘으면 invalid 없이 도달 티어만 낮게 끝난다', () => {
  const r = runWorld({ seed: 2, profile: 'low', valuesPath: FIXTURE, untilTier: 10, maxCalendarDays: 3 });
  assert.strictEqual(r.invalid, undefined);
  assert.ok(r.endState.calendarDay <= 4, `캘린더 초과: ${r.endState.calendarDay}`);
  assert.ok(r.tiers.length < 10);
});

test('aggregate: 중앙값/사분위 요약', () => {
  const fake = n => ({ tiers: [{ tier: 1 }], endState: { inAppMin: n * 60, calendarDay: n, reachedTier: 3 }, invalid: undefined });
  const agg = aggregate([1, 2, 3, 4].map(fake), 'mid');
  assert.strictEqual(agg.profile, 'mid');
  assert.strictEqual(agg.runs, 4);
  assert.strictEqual(agg.invalidRuns, 0);
  // R-7(선형보간) 기준: [1,2,3,4] → p25 1.75 / median 2.5 / p75 3.25
  assert.strictEqual(agg.inAppHours.median, 2.5);
  assert.strictEqual(agg.inAppHours.p25, 1.75);
  assert.strictEqual(agg.inAppHours.p75, 3.25);
});

test('실 values.json 스모크 — 로드/런 완주(존재할 때만)', { skip: !fs.existsSync(REAL_VALUES) }, () => {
  const r = runWorld({ seed: 1, profile: 'mid', valuesPath: REAL_VALUES, untilTier: 2, maxCalendarDays: 30 });
  assert.strictEqual(r.invalid, undefined, String(r.invalid));
  assertLedgerConsistent(r.ledger);
  assert.ok(r.tiers.length >= 1);
});

// F2 회귀 — settleGap 이 이미 클리핑된 gain 을 storeRevenue 에 다시 넣으면 손실이 항상 0이 된다(죽은 지표).
// 프로필 하나를 못박으면 수명/등급 리튠에 취약하므로 "적어도 한 프로필에서 손실이 잡힌다"로 검사한다.
test('금고 손실 지표가 구조적 0이 아니다', { skip: !fs.existsSync(REAL_VALUES) }, () => {
  const losses = ['low', 'mid', 'midNoTap', 'high', 'skilled'].map(profile => {
    const r = runWorld({ seed: 1, profile, valuesPath: REAL_VALUES });
    assert.ok(Number.isFinite(r.endState.vaultLostMoney) && r.endState.vaultLostMoney >= 0);
    return r.endState.vaultLostMoney;
  });
  assert.ok(losses.some(v => v > 0), `전 프로필 금고 손실 0 — 지표가 다시 죽었을 가능성: ${losses.join(',')}`);
});
