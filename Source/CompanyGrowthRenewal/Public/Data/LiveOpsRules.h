#pragma once

#include "CoreMinimal.h"
#include "Table/LiveOpsTables.h"
#include "Data/LiveOpsSaveData.h"
#include "JsonObjectConverter.h"

struct FLiveOpsRules
{
	// 기간 창 [Start, End)
	static bool IsWithin(int64 StartUnix, int64 EndUnix, int64 NowUnix) { return NowUnix >= StartUnix && NowUnix < EndUnix; }
	static bool IsActive(const FLiveOpsEventDef& Def, int64 NowUnix) { return IsWithin(Def.StartUnix, Def.EndUnix, NowUnix); }
	static bool IsActive(const FLiveOpsMailDef& Def, int64 NowUnix) { return IsWithin(Def.StartUnix, Def.EndUnix, NowUnix); }

	// [Start, End) 시각 창. End < Start 는 자정 넘김. 여러 창이 겹치면 곱
	static float HotTimeMultiplier(const FLiveOpsEventDef& Def, int32 HourKst)
	{
		float Mult = 1.0f;
		for (const FLiveOpsHotTimeWindow& W : Def.HotTime)
		{
			// End == Start 는 24시간 창, Multiplier <= 0 은 수익 0 — 데이터 실수로 보고 무시한다
			if (W.EndHourKst == W.StartHourKst || W.Multiplier <= 0.0f) continue;

			const bool bInside = W.EndHourKst > W.StartHourKst
				? (HourKst >= W.StartHourKst && HourKst < W.EndHourKst)
				: (HourKst >= W.StartHourKst || HourKst < W.EndHourKst);
			if (bInside) Mult *= W.Multiplier;
		}
		return Mult;
	}

	static bool IsMilestoneClaimable(const FLiveOpsEventProgress& P, const FLiveOpsEventDef& Def, int32 Index)
	{
		return Def.Milestones.IsValidIndex(Index) && !P.ClaimedMilestones.Contains(Index) && P.Points >= Def.Milestones[Index].Threshold;
	}

	static void ExpiredMilestoneRewards(const FLiveOpsEventProgress& P, const FLiveOpsEventDef& Def, TArray<FMissionReward>& Out)
	{
		Out.Reset();
		for (int32 i = 0; i < Def.Milestones.Num(); ++i)
		{
			if (IsMilestoneClaimable(P, Def, i)) Out.Append(Def.Milestones[i].Rewards);
		}
	}

	// 서버 운영 콘텐츠 정의는 DT 로더(InitializeLiveOpsTables)의 ensure 를 못 거치므로 같은 규칙을 여기서 본다
	template <typename T>
	static bool UniqueIds(const TArray<T>& Defs, const TCHAR* What, FString& OutError)
	{
		TSet<FString> Seen;
		for (const T& Def : Defs)
		{
			bool bAlready = false;
			Seen.Add(Def.Id, &bAlready);
			if (bAlready)
			{
				OutError = FString::Printf(TEXT("%s: duplicate Id %s"), What, *Def.Id);
				return false;
			}
		}
		return true;
	}

	static bool NoMoneyReward(const TArray<FMissionReward>& Rewards, const FString& Where, FString& OutError)
	{
		for (const FMissionReward& R : Rewards)
		{
			if (R.ResourceType == EResourceType::Money)
			{
				OutError = FString::Printf(TEXT("%s: Money reward is forbidden"), *Where);
				return false;
			}
		}
		return true;
	}

	static bool ValidateEvents(const TArray<FLiveOpsEventDef>& Defs, FString& OutError)
	{
		if (!UniqueIds(Defs, TEXT("Event"), OutError)) return false;
		for (const FLiveOpsEventDef& Def : Defs)
		{
			for (const FLiveOpsMilestone& M : Def.Milestones)
			{
				if (!NoMoneyReward(M.Rewards, FString::Printf(TEXT("Event %s"), *Def.Id), OutError)) return false;
			}
			for (const FLiveOpsHotTimeWindow& W : Def.HotTime)
			{
				if (W.StartHourKst < 0 || W.StartHourKst > 23 || W.EndHourKst < 0 || W.EndHourKst > 23)
				{
					OutError = FString::Printf(TEXT("Event %s: hot time hour out of [0, 23]"), *Def.Id);
					return false;
				}
				if (W.EndHourKst == W.StartHourKst)
				{
					OutError = FString::Printf(TEXT("Event %s: hot time End == Start"), *Def.Id);
					return false;
				}
				if (W.Multiplier <= 0.0f)
				{
					OutError = FString::Printf(TEXT("Event %s: hot time Multiplier must be > 0"), *Def.Id);
					return false;
				}
			}
		}
		return true;
	}

	static bool ValidateNotices(const TArray<FLiveOpsNoticeDef>& Defs, FString& OutError)
	{
		return UniqueIds(Defs, TEXT("Notice"), OutError);
	}

	static bool ValidateMails(const TArray<FLiveOpsMailDef>& Defs, FString& OutError)
	{
		if (!UniqueIds(Defs, TEXT("Mail"), OutError)) return false;
		for (const FLiveOpsMailDef& Def : Defs)
		{
			if (!NoMoneyReward(Def.Rewards, FString::Printf(TEXT("Mail %s"), *Def.Id), OutError)) return false;
		}
		return true;
	}

	template <typename T>
	static bool ParseArray(const FString& Json, TArray<T>& Out)
	{
		TArray<T> Tmp;
		if (!FJsonObjectConverter::JsonArrayStringToUStruct<T>(Json, &Tmp)) return false;
		Out = MoveTemp(Tmp);
		return true;
	}

	static bool ParseEvents(const FString& Json, TArray<FLiveOpsEventDef>& Out) { return ParseArray(Json, Out); }
	static bool ParseNotices(const FString& Json, TArray<FLiveOpsNoticeDef>& Out) { return ParseArray(Json, Out); }
	static bool ParseMails(const FString& Json, TArray<FLiveOpsMailDef>& Out) { return ParseArray(Json, Out); }

	// ===== 운영 콘텐츠 `GET /config/liveops` (3단계 설계 §5.2) =====

	// 응답 liveops 의 키 = 서버 문서 필드 events/notices/mails 의 이름(키 이름은 옛 TitleData 키 그대로)
	static const TCHAR* ConfigKeyEvents() { return TEXT("LiveOps.Events"); }
	static const TCHAR* ConfigKeyNotices() { return TEXT("LiveOps.Notices"); }
	static const TCHAR* ConfigKeyMails() { return TEXT("LiveOps.Mails"); }

	struct FConfigResponse
	{
		int64 Version = 0;
		/** 클라가 보낸 v 와 서버 version 이 같다 ― liveops 없음, 아무것도 바꾸지 않는다 */
		bool bUnchanged = false;
		/** 문서에 있는 키만(키 = 위 Config 키, 값 = JSON 배열 문자열) */
		TMap<FString, FString> Values;
	};

	/** 봉투 최상위 `{ version, unchanged:true }` 또는 `{ version, liveops:{...} }`. version 이 없거나 음수면 false */
	static bool ParseConfigResponse(const FJsonObject& Root, FConfigResponse& Out)
	{
		Out = FConfigResponse();
		double VersionNumber = -1.0;
		if (!Root.TryGetNumberField(TEXT("version"), VersionNumber) || VersionNumber < 0.0)
		{
			return false;
		}
		Out.Version = static_cast<int64>(VersionNumber);
		bool bUnchanged = false;
		if (Root.TryGetBoolField(TEXT("unchanged"), bUnchanged) && bUnchanged)
		{
			Out.bUnchanged = true;
			return true;
		}
		const TSharedPtr<FJsonObject>* LiveOps = nullptr;
		if (!Root.TryGetObjectField(TEXT("liveops"), LiveOps) || !LiveOps || !LiveOps->IsValid())
		{
			return false;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*LiveOps)->Values)
		{
			FString Json;
			// 값이 문자열이 아니면 그 키는 없는 것으로 본다(기본 정의로 돌아간다)
			// TryGetString 은 숫자·불도 문자열로 바꿔 성공하므로 값 종류를 먼저 본다
			if (Pair.Value.IsValid() && Pair.Value->Type == EJson::String && Pair.Value->TryGetString(Json))
			{
				Out.Values.Add(Pair.Key, Json);
			}
		}
		return true;
	}

	/** 요청 경로 ― 가진 version 이 있으면 `?v=` 로 보내 바뀌지 않았으면 본문을 받지 않는다 */
	static FString ConfigPath(bool bHasKnownVersion, int64 KnownVersion)
	{
		return bHasKnownVersion
			? FString::Printf(TEXT("/config/liveops?v=%lld"), KnownVersion)
			: FString(TEXT("/config/liveops"));
	}

	enum class EConfigKeyResult : uint8
	{
		/** 응답에 키가 없다 ― 기본 정의(DT) */
		Absent,
		Applied,
		/** JSON 파싱 실패 ― 기본 정의(DT) */
		ParseFailed,
		/** 검증 실패 ― 기본 정의(DT) */
		Invalid,
	};

	/**
	 * 바뀐 응답(= 문서 전체) 한 키 적용. 키 단위 통째 교체(빈 배열도 교체), 키 없음·파싱/검증 실패 = 기본 정의.
	 * 서버 `mergeLiveOps`(키 없음·검증 실패 = 카탈로그)와 같은 결과라 화면과 수령 검증이 같은 정의를 본다.
	 */
	template <typename T>
	static EConfigKeyResult ResolveConfigKey(const TMap<FString, FString>& Values, const TCHAR* Key, const TArray<T>& Defaults,
		bool (*Validate)(const TArray<T>&, FString&), TArray<T>& Out, FString& OutError)
	{
		OutError.Reset();
		const FString* Json = Values.Find(Key);
		if (!Json)
		{
			Out = Defaults;
			return EConfigKeyResult::Absent;
		}
		TArray<T> Parsed;
		if (!ParseArray(*Json, Parsed))
		{
			OutError = TEXT("parse");
			Out = Defaults;
			return EConfigKeyResult::ParseFailed;
		}
		if (!Validate(Parsed, OutError))
		{
			Out = Defaults;
			return EConfigKeyResult::Invalid;
		}
		Out = MoveTemp(Parsed);
		return EConfigKeyResult::Applied;
	}

	/** 실패 뒤 다음 요청까지(초) ― 30 → 120 → 600 상한 */
	static float ConfigRetryDelaySeconds(int32 FailureCount)
	{
		static constexpr float Delays[] = { 30.0f, 120.0f, 600.0f };
		const int32 Index = FMath::Clamp(FailureCount - 1, 0, static_cast<int32>(UE_ARRAY_COUNT(Delays)) - 1);
		return Delays[Index];
	}
};
