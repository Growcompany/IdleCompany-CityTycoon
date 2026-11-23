// Fill out your copyright notice in the Description page of Project Settings.

#include "Data/CloudSaveRules.h"

#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Misc/Compression.h"
#include "Misc/SecureHash.h"

namespace
{
	// 유니티 빌드에서 같은 묶음의 다른 파일과 부딪히지 않게 파일 고유 이름을 쓴다
	int64 CloudSaveRulesReadInt(const FJsonObject& Object, const TCHAR* Field, int64 Fallback)
	{
		double Number = 0.0;
		if (Object.TryGetNumberField(Field, Number))
		{
			return static_cast<int64>(Number);
		}
		FString Text;
		if (Object.TryGetStringField(Field, Text) && !Text.IsEmpty() && Text.IsNumeric())
		{
			return FCString::Atoi64(*Text);
		}
		return Fallback;
	}
}

const TCHAR* FCloudSaveRules::LexMetaVerdict(ECloudMetaVerdict Verdict)
{
	switch (Verdict)
	{
	case ECloudMetaVerdict::InSync:         return TEXT("in-sync");
	case ECloudMetaVerdict::AdoptOwnUpload: return TEXT("adopt");
	case ECloudMetaVerdict::RemoteMissing:  return TEXT("remote-missing");
	default:                                return TEXT("conflict");
	}
}

const TCHAR* FCloudSaveRules::LexUploadBlock(ECloudUploadBlock Block)
{
	switch (Block)
	{
	case ECloudUploadBlock::None:        return TEXT("none");
	case ECloudUploadBlock::NotGoogle:   return TEXT("not-google");
	case ECloudUploadBlock::NotSignedIn: return TEXT("not-signed-in");
	case ECloudUploadBlock::SaveFrozen:  return TEXT("save-frozen");
	case ECloudUploadBlock::Background:  return TEXT("background");
	case ECloudUploadBlock::MetaPending: return TEXT("meta-pending");
	case ECloudUploadBlock::Conflict:    return TEXT("conflict");
	case ECloudUploadBlock::Blocked:     return TEXT("blocked");
	case ECloudUploadBlock::InFlight:    return TEXT("in-flight");
	default:                             return TEXT("backoff");
	}
}

// ===== 코덱 =====

bool FCloudSaveRules::EncodeUpload(const TArray<uint8>& RawBytes, FCloudSaveEncoded& OutEncoded, FString& OutError)
{
	OutEncoded = FCloudSaveEncoded();
	if (RawBytes.Num() == 0)
	{
		OutError = TEXT("empty save");
		return false;
	}
	if (RawBytes.Num() > MaxRawBytes)
	{
		OutError = FString::Printf(TEXT("save is %d bytes (limit %lld)"), RawBytes.Num(), MaxRawBytes);
		return false;
	}

	int32 CompressedSize = FCompression::CompressMemoryBound(NAME_Zlib, RawBytes.Num());
	TArray<uint8> Compressed;
	Compressed.SetNumUninitialized(CompressedSize);
	if (!FCompression::CompressMemory(NAME_Zlib, Compressed.GetData(), CompressedSize, RawBytes.GetData(), RawBytes.Num()))
	{
		OutError = TEXT("zlib compress failed");
		return false;
	}
	Compressed.SetNum(CompressedSize);

	OutEncoded.DataBase64 = FBase64::Encode(Compressed);
	if (OutEncoded.DataBase64.Len() > MaxDataChars)
	{
		OutError = FString::Printf(TEXT("data is %d chars (limit %lld)"), OutEncoded.DataBase64.Len(), MaxDataChars);
		OutEncoded = FCloudSaveEncoded();
		return false;
	}

	uint8 Digest[FSHA1::DigestSize];
	FSHA1::HashBuffer(RawBytes.GetData(), static_cast<uint64>(RawBytes.Num()), Digest);
	OutEncoded.Sha1Hex = BytesToHex(Digest, FSHA1::DigestSize);
	OutEncoded.RawBytes = RawBytes.Num();
	return true;
}

bool FCloudSaveRules::DecodeBackupData(const FString& DataBase64, const FString& Sha1Hex, int64 RawBytes,
	TArray<uint8>& OutBytes, FString& OutError)
{
	OutBytes.Reset();
	if (RawBytes <= 0 || RawBytes > MaxRawBytes)
	{
		OutError = FString::Printf(TEXT("rawBytes out of range (%lld)"), RawBytes);
		return false;
	}
	TArray<uint8> Compressed;
	if (DataBase64.IsEmpty() || !FBase64::Decode(DataBase64, Compressed) || Compressed.Num() == 0)
	{
		OutError = TEXT("base64 decode failed");
		return false;
	}
	OutBytes.SetNumUninitialized(static_cast<int32>(RawBytes));
	if (!FCompression::UncompressMemory(NAME_Zlib, OutBytes.GetData(), static_cast<int32>(RawBytes),
		Compressed.GetData(), Compressed.Num()))
	{
		OutBytes.Reset();
		OutError = TEXT("zlib inflate failed");
		return false;
	}
	uint8 Digest[FSHA1::DigestSize];
	FSHA1::HashBuffer(OutBytes.GetData(), static_cast<uint64>(OutBytes.Num()), Digest);
	if (!BytesToHex(Digest, FSHA1::DigestSize).Equals(Sha1Hex, ESearchCase::IgnoreCase))
	{
		OutBytes.Reset();
		OutError = TEXT("sha1 mismatch");
		return false;
	}
	return true;
}

// ===== 응답 =====

bool FCloudSaveRules::ParseMeta(const FJsonObject& Object, FCloudBackupMeta& OutMeta)
{
	OutMeta = FCloudBackupMeta();
	if (!Object.TryGetBoolField(TEXT("exists"), OutMeta.bExists))
	{
		return false;
	}
	OutMeta.Generation = CloudSaveRulesReadInt(Object, TEXT("generation"), 0);
	OutMeta.SavedAtUnix = CloudSaveRulesReadInt(Object, TEXT("savedAtUnix"), 0);
	// 서버는 시각이 없으면 null 을 준다 ― 0 으로 읽는다
	OutMeta.UploadedAtUnix = CloudSaveRulesReadInt(Object, TEXT("uploadedAt"), 0);
	OutMeta.RawBytes = CloudSaveRulesReadInt(Object, TEXT("rawBytes"), 0);
	const TSharedPtr<FJsonObject>* Summary = nullptr;
	if (Object.TryGetObjectField(TEXT("summary"), Summary) && Summary && Summary->IsValid())
	{
		OutMeta.HqLevel = static_cast<int32>(CloudSaveRulesReadInt(**Summary, TEXT("hqLevel"), 0));
		(*Summary)->TryGetStringField(TEXT("marketCapStr"), OutMeta.MarketCapStr);
	}
	return OutMeta.Generation >= 0;
}

bool FCloudSaveRules::ParseUploadResult(const FJsonObject& Result, bool& bOutAccepted, int64& OutGeneration)
{
	bOutAccepted = false;
	OutGeneration = 0;
	if (!Result.TryGetBoolField(TEXT("accepted"), bOutAccepted))
	{
		return false;
	}
	OutGeneration = CloudSaveRulesReadInt(Result, TEXT("generation"), -1);
	return OutGeneration >= 0;
}

ECloudUploadFailure FCloudSaveRules::ClassifyUploadFailure(int32 HttpStatus, const FString& Code)
{
	if (HttpStatus == 401)
	{
		return ECloudUploadFailure::AuthRetry;
	}
	if (HttpStatus == 409 && Code == TEXT("VERSION_CONFLICT"))
	{
		return ECloudUploadFailure::VersionConflict;
	}
	if (HttpStatus == 409 && Code == TEXT("ACCOUNT_NOT_LINKED"))
	{
		return ECloudUploadFailure::NotLinked;
	}
	// 형식 오류(400)·과대 본문(413)·빌드 게이트·차단·삭제 중(403)은 같은 요청을 다시 보내도 같다
	if (HttpStatus == 400 || HttpStatus == 403 || HttpStatus == 413)
	{
		return ECloudUploadFailure::Blocked;
	}
	return ECloudUploadFailure::Transient;
}

// ===== 정책 =====

ECloudUploadBlock FCloudSaveRules::EvaluateUploadGate(const FCloudUploadGateInputs& In)
{
	if (In.Kind != EAuthAccountKind::Google)
	{
		return ECloudUploadBlock::NotGoogle;
	}
	if (!In.bSignedIn)
	{
		return ECloudUploadBlock::NotSignedIn;
	}
	if (In.bSaveFrozen)
	{
		return ECloudUploadBlock::SaveFrozen;
	}
	if (In.bInBackground)
	{
		return ECloudUploadBlock::Background;
	}
	if (!In.bMetaChecked)
	{
		return ECloudUploadBlock::MetaPending;
	}
	if (In.bConflict)
	{
		return ECloudUploadBlock::Conflict;
	}
	if (In.bBlocked)
	{
		return ECloudUploadBlock::Blocked;
	}
	if (In.bInFlight)
	{
		return ECloudUploadBlock::InFlight;
	}
	if (In.RetryAfterUnix > 0 && In.NowUnix < In.RetryAfterUnix)
	{
		return ECloudUploadBlock::Backoff;
	}
	return ECloudUploadBlock::None;
}

bool FCloudSaveRules::IsIntervalUploadDue(bool bCommittedSinceUpload, int64 NowUnix, int64 LastUploadedUnix)
{
	if (!bCommittedSinceUpload)
	{
		return false;
	}
	if (LastUploadedUnix <= 0)
	{
		return true;
	}
	return NowUnix - LastUploadedUnix >= UploadIntervalSeconds;
}

int64 FCloudSaveRules::RetryDelaySeconds(int32 FailureCount)
{
	static constexpr int64 Delays[] = { 60, 120, 300, 600 };
	const int32 Index = FMath::Clamp(FailureCount - 1, 0, static_cast<int32>(UE_ARRAY_COUNT(Delays)) - 1);
	return Delays[Index];
}

ECloudMetaVerdict FCloudSaveRules::ResolveRemoteMeta(int64 LocalGeneration, const FCloudBackupMeta& Remote,
	int64 OwnSavedAtUnixA, int64 OwnSavedAtUnixB)
{
	if (!Remote.bExists)
	{
		return LocalGeneration == 0 ? ECloudMetaVerdict::InSync : ECloudMetaVerdict::RemoteMissing;
	}
	if (Remote.Generation == LocalGeneration)
	{
		return ECloudMetaVerdict::InSync;
	}
	const bool bOwnFile = Remote.SavedAtUnix > 0
		&& (Remote.SavedAtUnix == OwnSavedAtUnixA || Remote.SavedAtUnix == OwnSavedAtUnixB);
	if (Remote.Generation == LocalGeneration + 1 && bOwnFile)
	{
		return ECloudMetaVerdict::AdoptOwnUpload;
	}
	return ECloudMetaVerdict::Conflict;
}
