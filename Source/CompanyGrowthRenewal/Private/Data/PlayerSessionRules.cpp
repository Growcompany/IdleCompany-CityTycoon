#include "Data/PlayerSessionRules.h"

#include "Data/CloudCommerceRules.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Utils/CloudHttp.h"

namespace
{
	// 유니티 빌드에서 익명 네임스페이스도 묶음 전체에 보인다 ― 파일 고유 접두를 붙인다
	FString SessionRulesSerializeCondensed(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	double SessionRulesSanitizeSeconds(double Value)
	{
		return FMath::IsFinite(Value) ? FMath::Max(0.0, Value) : 0.0;
	}

	void SessionRulesReadSeconds(const FJsonObject& Object, const TCHAR* FieldName, double& OutSeconds)
	{
		double Value = 0.0;
		OutSeconds = Object.TryGetNumberField(FieldName, Value) ? SessionRulesSanitizeSeconds(Value) : 0.0;
	}
}

const TCHAR* FPlayerSessionRules::LexOpenKind(ESessionOpenKind Kind)
{
	return Kind == ESessionOpenKind::Resume ? TEXT("resume") : TEXT("start");
}

FString FPlayerSessionRules::BuildOpenBody(ESessionOpenKind Kind, const FString& OpId, double UnsyncedOnlineSeconds)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("kind"), LexOpenKind(Kind));
	Body->SetStringField(TEXT("opId"), OpId);
	// 정수 초로 내려 보낸다 ― 클라는 서버가 실제로 뺀 unsyncedUsed 만 차감하므로 버린 소수는 카운터에 남는다
	Body->SetNumberField(TEXT("unsyncedOnlineSeconds"), FMath::FloorToDouble(SessionRulesSanitizeSeconds(UnsyncedOnlineSeconds)));
	return SessionRulesSerializeCondensed(Body);
}

FString FPlayerSessionRules::BuildTickBody()
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("kind"), TEXT("tick"));
	return SessionRulesSerializeCondensed(Body);
}

bool FPlayerSessionRules::ParseHeartbeatResult(const TSharedPtr<FJsonObject>& Result, FSessionHeartbeatResult& Out, FString& OutError)
{
	OutError.Reset();
	if (!Result.IsValid())
	{
		OutError = TEXT("result 객체 없음");
		return false;
	}

	FSessionHeartbeatResult Parsed;
	if (!Result->TryGetStringField(TEXT("kind"), Parsed.Kind) ||
		!(Parsed.Kind.Equals(TEXT("start"), ESearchCase::CaseSensitive)
			|| Parsed.Kind.Equals(TEXT("resume"), ESearchCase::CaseSensitive)
			|| Parsed.Kind.Equals(TEXT("tick"), ESearchCase::CaseSensitive)))
	{
		OutError = FString::Printf(TEXT("result.kind 를 모름 ('%s')"), *Parsed.Kind);
		return false;
	}
	if (!Result->TryGetBoolField(TEXT("accepted"), Parsed.bAccepted))
	{
		OutError = TEXT("result.accepted 없음");
		return false;
	}

	SessionRulesReadSeconds(*Result, TEXT("offlineSeconds"), Parsed.OfflineSeconds);
	SessionRulesReadSeconds(*Result, TEXT("unsyncedUsed"), Parsed.UnsyncedUsed);
	Result->TryGetNumberField(TEXT("intervalStart"), Parsed.IntervalStart);
	Result->TryGetNumberField(TEXT("intervalEnd"), Parsed.IntervalEnd);
	Result->TryGetNumberField(TEXT("capSeconds"), Parsed.CapSeconds);

	Out = MoveTemp(Parsed);
	return true;
}

double FPlayerSessionRules::AccumulateUnsynced(double Current, double FrameDeltaSeconds)
{
	const double Base = SessionRulesSanitizeSeconds(Current);
	if (!FMath::IsFinite(FrameDeltaSeconds) || FrameDeltaSeconds <= 0.0)
	{
		return Base;
	}
	return Base + FMath::Min(FrameDeltaSeconds, MaxUnsyncedStepSeconds);
}

double FPlayerSessionRules::SubtractUnsynced(double Current, double Used)
{
	// 보낸 뒤 쌓인 몫은 남긴다 ― 0 으로 비우면 그 사이 플레이가 다음 열기에서 오프라인으로 다시 세진다
	return FMath::Max(0.0, SessionRulesSanitizeSeconds(Current) - SessionRulesSanitizeSeconds(Used));
}

bool FPlayerSessionRules::CanSendTick(const FSessionTickGate& Gate)
{
	return !Gate.CurrentPid.IsEmpty()
		&& Gate.OpenedPid.Equals(Gate.CurrentPid, ESearchCase::CaseSensitive)
		&& !Gate.bOpenInFlight
		&& !Gate.bAwaitingResume;
}

bool FPlayerSessionRules::ShouldReplayJournal(const FPlayerSessionOpenJournal& Journal, const FString& CurrentPid)
{
	return Journal.IsPending()
		&& !CurrentPid.IsEmpty()
		&& Journal.Pid.Equals(CurrentPid, ESearchCase::CaseSensitive);
}

ESessionOpenStep FPlayerSessionRules::ClassifyOpenOutcome(const FCloudOpResult& Result)
{
	// 계정 차단·빌드 게이트(FORBIDDEN)는 재시도로 풀리지 않는다 ― 서버 기준점이 그대로라 포기해도 다음 실행의 열기가 구간을 받는다
	if (!Result.bOk && (Result.Code == CloudErr::AccountBanned || Result.Code == CloudErr::Forbidden))
	{
		return ESessionOpenStep::Abandon;
	}

	switch (FCloudCommerceRules::Classify(Result))
	{
	case ECloudOpResolution::Succeeded:
		return ESessionOpenStep::Applied;
	case ECloudOpResolution::Unresolved:
		return ESessionOpenStep::Retry;
	default:
		return ESessionOpenStep::Abandon;
	}
}

FCloudOpResult FPlayerSessionRules::ToOpResult(const FCloudResponse& Response, const FString& OpId)
{
	FCloudOpResult Result;
	Result.bOk = Response.bOk;
	Result.Code = Response.Code.IsEmpty() ? NAME_None : FName(*Response.Code);
	Result.Message = Response.Message;
	Result.HttpStatus = Response.HttpStatus;
	Result.Result = Response.Result;
	Result.OpId = OpId;

	if (Response.Root.IsValid())
	{
		const TSharedPtr<FJsonObject>* OpObject = nullptr;
		if (Response.Root->TryGetObjectField(TEXT("op"), OpObject) && OpObject && OpObject->IsValid())
		{
			(*OpObject)->TryGetBoolField(TEXT("replayed"), Result.bReplayed);
		}
	}
	return Result;
}
