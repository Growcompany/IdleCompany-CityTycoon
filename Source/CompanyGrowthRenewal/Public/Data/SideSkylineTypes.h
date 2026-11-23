#pragma once

#include "CoreMinimal.h"
#include "Data/SideSkylineAce.h"
#include "Table/MissionTable.h"
#include "SideSkylineTypes.generated.h"

/** 등반을 막는 이유. UI 가 문구를 고르는 단일 기준 — 화면마다 다른 문장을 쓰지 않는다. */
UENUM(BlueprintType)
enum class ESkylineBlockReason : uint8
{
	None = 0,
	HQLocked,
	IndustryLocked, // 탑의 산업이 아직 해금되지 않았다
	NoAce,          // 에이스 슬롯이 전부 빈 칸
	NoEntry,        // 입장권 0
	MaxFloor,       // 최고 층 도달
	PowerShort      // 다음 한 층도 못 넘는다 — 입장권은 쓰지 않는다(설계 §0-4)
};

/** 탑 하나의 층 요구치 곡선. Required(f) = Base × Mul^(f-1) × (보스 층이면 BossMul). */
USTRUCT(BlueprintType)
struct FSkylineCurve
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	float Base = 68.f;

	UPROPERTY(BlueprintReadOnly)
	float Mul = 1.05f;

	/** 0 이하면 보스 층 없음. */
	UPROPERTY(BlueprintReadOnly)
	int32 BossEvery = 10;

	UPROPERTY(BlueprintReadOnly)
	float BossMul = 1.6f;

	/** 일반 층 조건 대상 에이스의 파워 배율. 1 미만이어도 깎지는 않는다(조건은 올려 주기만 한다). */
	UPROPERTY(BlueprintReadOnly)
	float ConditionMul = 1.5f;

	UPROPERTY(BlueprintReadOnly)
	int32 MaxFloor = 100;
};

/** 등반 중 한 층의 판정 결과. 화면은 이 값을 재생만 한다. */
USTRUCT(BlueprintType)
struct FSkylineFloorBeat
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int32 Floor = 0;

	UPROPERTY(BlueprintReadOnly)
	bool bBoss = false;

	/** 일반 층에서 뽑힌 입주사 행. 보스 층·빈 풀이면 NAME_None. */
	UPROPERTY(BlueprintReadOnly)
	FName TenantRow;

	/** 조건 대상 = FSkylineRunResult::Aces 의 인덱스. 보스 층·에이스 0명이면 INDEX_NONE. */
	UPROPERTY(BlueprintReadOnly)
	int32 ConditionAceIndex = INDEX_NONE;

	/** 팀 파워 + FSideContentRules::SkylineConditionBonus(조건 칸 파워) — 정수. */
	UPROPERTY(BlueprintReadOnly)
	float EffectivePower = 0.f;

	UPROPERTY(BlueprintReadOnly)
	float Requirement = 0.f;

	UPROPERTY(BlueprintReadOnly)
	bool bPassed = false;
};

/**
 * 등반 1회의 결과. **계산은 한 번, 연출은 층 단위**(설계 v0.8 §모듈2) —
 * 사무실 씬은 이 구조체를 재생만 하고 다시 판정하지 않는다.
 */
USTRUCT(BlueprintType)
struct FSkylineRunResult
{
	GENERATED_BODY()

	/** 등반 직전의 최고 층. */
	UPROPERTY(BlueprintReadOnly)
	int32 FromFloor = 0;

	/** 등반 뒤의 최고 층. FromFloor 와 같으면 한 층도 못 올랐다는 뜻이다. */
	UPROPERTY(BlueprintReadOnly)
	int32 ReachedFloor = 0;

	/** 막힌 층(= ReachedFloor + 1). 최고 층에 닿았으면 0. */
	UPROPERTY(BlueprintReadOnly)
	int32 StopFloor = 0;

	/** 막힌 층의 요구치. 결과 카드가 "무엇 때문에 멈췄는지" 를 말하는 유일한 숫자. */
	UPROPERTY(BlueprintReadOnly)
	float StopRequirement = 0.0f;

	/** 이번 등반에 쓴 팀의 파워. 결과 카드가 요구치와 나란히 보여 준다. */
	UPROPERTY(BlueprintReadOnly)
	float TeamPower = 0.0f;

	/** 등반한 탑(DT_SkylineTower RowName). */
	UPROPERTY(BlueprintReadOnly)
	FName TowerKey;

	/** 등반 시점의 에이스 스냅샷. FSkylineFloorBeat::ConditionAceIndex 가 이 배열을 가리킨다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FSkylineAce> Aces;

	/** 층별 판정. 마지막 원소 = 멈춘 층(bPassed=false) 또는 최고 층 도달(bPassed=true). */
	UPROPERTY(BlueprintReadOnly)
	TArray<FSkylineFloorBeat> Floors;

	/** 이번에 넘은 보스 층들. 비면 관문을 하나도 못 넘었다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<int32> ClearedBossFloors;

	/** 이번에 처음 깬 층들(오름차순). 사무실 씬이 한 칸씩 재생하는 대상. */
	UPROPERTY(BlueprintReadOnly)
	TArray<int32> ClearedFloors;

	/** 층별 1회성 보상을 전부 합친 것. 지급은 Climb 안에서 이미 끝났다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FMissionReward> Rewards;

	/** 한 층이라도 올랐는가 = 입장권을 썼는가. */
	bool DidClimb() const { return ReachedFloor > FromFloor; }
};
